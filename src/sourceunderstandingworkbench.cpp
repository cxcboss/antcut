#include "studio.h"
#include "common.h"
#include "core/analysisinput.h"
#include "core/diagnostics.h"
#include "core/edits.h"
#include "core/sourceanalysis.h"
#include "core/sourceunderstanding.h"
#include "core/sourceunderstandingcatalog.h"
#include "core/understandingproviderprojection.h"
#include "sourceunderstandingrecognitionview.h"
#include "sourceunderstandingplanproof.h"
#include "longsourcerecognitionhost.h"
#include "typedproposalproof.h"
#include "core/sourceprofileprobe.h"
#include "core/sourceclock16store.h"
#include "media/audiotiming.h"
#include "media/sourcenativepcmclock.h"
#include "media/source48queueproof.h"
#include "core/sourceunderstandingtimedtextstore.h"
#include "media/sourceaudiocache.h"
#include "projectroute.h"
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFutureWatcher>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QSysInfo>
#include <QTemporaryDir>
#include <QThread>
#include <QTimer>
#include <QUrl>
#include <QtConcurrent>
#include <limits>
#include <utility>
#ifdef Q_OS_MACOS
#include <sys/sysctl.h>
#elif defined(Q_OS_WIN)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace {
quint64 understandingPhysicalMemoryBytes() {
#ifdef Q_OS_MACOS
    quint64 bytes=0;size_t size=sizeof(bytes);
    if(sysctlbyname("hw.memsize",&bytes,&size,nullptr,0)==0)return bytes;
#elif defined(Q_OS_WIN)
    MEMORYSTATUSEX memory{};memory.dwLength=sizeof(memory);
    if(GlobalMemoryStatusEx(&memory))return memory.ullTotalPhys;
#endif
    return 0;
}
// Explicit manual recognition only. A private route certificate is created
// by reidentifyAsset, never inferred from provider text or a library scan.
bool sourceUnderstandingEnabled() {
    return qEnvironmentVariableIntValue("ANTCUT_SOURCE_UNDERSTANDING_ENABLE")==1;
}
QJsonObject understandingRoute(QJsonObject saved,const QString&selected){
    return SourceUnderstandingPlanProof::recognitionRoute(std::move(saved),selected);
}
struct ManualUnderstandingWork {
    QTemporaryDir scratch;
    QString staged,stagedSignature,stagedStamp,digest,helper,helperStamp,helperDigest,probe,probeStamp,probeDigest;
    QString visualDecoder,visualDecoderStamp,visualDecoderDigest;
    QJsonObject profile,audio,audioReceipt;
    SourceClock16::Result nativeClock16;
    bool hasAudio=false;
    QString unavailableSpeechPhase;
    SourceUnderstandingCatalog::Lease lease;
    QJsonObject plan;
    ManualUnderstandingWork():scratch(QDir::temp().filePath("antcut-understanding-XXXXXX")){}
    ~ManualUnderstandingWork() {
        // Only our private staged input, never an original user file.
        if(!staged.isEmpty())QFile::setPermissions(staged,QFileDevice::ReadOwner|QFileDevice::WriteOwner);
    }
};
QString understandingVisualDecoder(const QString &helper) {
#ifdef Q_OS_WIN
    // Match the actual Windows helper's resolver; its process inherits the
    // host PATH unchanged. Do not equate the probe with the frame decoder.
    const QDir bin=QFileInfo(helper).absoluteDir();
    for(const auto &file:{bin.filePath("Helpers/ffmpeg.exe"),bin.filePath("ffmpeg.exe")})
        if(QFileInfo(file).isFile())return QFileInfo(file).canonicalFilePath();
    return QFileInfo(QStandardPaths::findExecutable("ffmpeg")).canonicalFilePath();
#else
    Q_UNUSED(helper);
    return {}; // Native AVFoundation decoder is bound to helper + platform.
#endif
}
bool copyUnderstandingSource(ManualUnderstandingWork &work,const QString &source,const QString &signature,
    const QString &stamp,const std::function<bool()> &cancelled) {
    constexpr qint64 maxBytes=1024LL*1024*1024;
    const auto before=QFileInfo(source).size();
    if(cancelled()||!work.scratch.isValid()||before<=0||before>maxBytes||stamp.isEmpty()||
       analysisFileSignature(source)!=signature||SourceAudioCache::strongFileStamp(source)!=stamp)return false;
    // Preserve at least 5 GiB of working space even before the bounded copy.
    const QStorageInfo storage(work.scratch.path());
    constexpr qint64 reserve=5LL*1024*1024*1024;
    if(!storage.isValid()||!storage.isReady()||storage.bytesAvailable()<reserve+before)return false;
    const auto original=SourceAudioCache::fileDigest(source,cancelled);
    if(original.isEmpty()||cancelled())return false;
    auto suffix=QFileInfo(source).suffix();
    static const QRegularExpression simpleSuffix("^[A-Za-z0-9]{1,12}$");
    if(!simpleSuffix.match(suffix).hasMatch())suffix="media";
    work.staged=work.scratch.filePath("source."+suffix);
    QFile in(source),out(work.staged);
    if(!in.open(QIODevice::ReadOnly)||!out.open(QIODevice::WriteOnly|QIODevice::NewOnly))return false;
    QCryptographicHash hash(QCryptographicHash::Sha256);
    qint64 total=0;
    while(!in.atEnd()){
        if(cancelled())return false;
        const auto block=in.read(1024*1024);
        if(block.isEmpty()||total>maxBytes-block.size()||out.write(block)!=block.size())return false;
        total+=block.size();hash.addData(block);
    }
    if(in.error()!=QFileDevice::NoError||!out.flush()||out.error()!=QFileDevice::NoError||total!=before)return false;
    in.close();out.close();
    if(!QFile::setPermissions(work.staged,QFileDevice::ReadOwner))return false;
    work.stagedSignature=analysisFileSignature(work.staged);
    work.stagedStamp=SourceAudioCache::strongFileStamp(work.staged);
    work.digest=QString::fromLatin1(hash.result().toHex());
    return !work.stagedStamp.isEmpty()&&!work.stagedSignature.isEmpty()&&work.digest==original&&
        analysisFileSignature(source)==signature&&SourceAudioCache::strongFileStamp(source)==stamp&&
        SourceAudioCache::fileDigest(source,cancelled)==work.digest&&
        SourceAudioCache::fileDigest(work.staged,cancelled)==work.digest&&!cancelled();
}
bool containsRecognitionCredential(const QJsonValue&value,const QString&secret){
    if(secret.isEmpty())return false;
    const auto matches=[&](const QString &s){return s==secret||(secret.size()>=8&&s.contains(secret));};
    if(value.isString())return matches(value.toString());
    if(value.isArray())for(auto v:value.toArray())if(containsRecognitionCredential(v,secret))return true;
    const auto object=value.toObject();
    for(auto it=object.constBegin();it!=object.constEnd();++it)
        if(matches(it.key())||containsRecognitionCredential(it.value(),secret))return true;
    return false;
}
bool understoodVisualCurrent(const QJsonObject &data,const QJsonObject &sampling,const QString &model) {
    if(data.value("visualEvidenceVersion")!=1||!data.value("segments").isArray()||
       data.contains("nativeVisualEvidenceVersion")||data.contains("visualTextEvidenceVersion"))return false;
    const auto expected=sampling.value("samples").toArray(),actual=data.value("segments").toArray();
    if(expected.isEmpty()||expected.size()!=actual.size())return false;
    qint64 previous=-1;
    for(qsizetype i=0;i<actual.size();++i){
        const auto row=actual.at(i).toObject(),window=expected.at(i).toObject();
        const auto observation=row.value("visualObservation").toObject(),identity=row.value("visualSampleIdentity").toObject();
        qint64 at;
        if(row.value("startMs")!=window.value("startMs")||row.value("endMs")!=window.value("endMs")||
           !MultimodalEvidence::number(row.value("sampleMs"),at)||at<=previous||
           at<window.value("startMs").toInteger()||at>=window.value("endMs").toInteger()||
           row.value("visualProvider")!=model||observation.value("frameId")!=QString("f%1").arg(i)||
           row.value("description")!=observation.value("scene")||row.contains("ocr")||
           identity.size()!=2||!MultimodalEvidence::frameDigest(identity.value("jpegSha256")))return false;
        previous=at;
        const auto t=identity.value("timestamp").toObject();
        if(t.value("status")=="unavailable"){if(t.size()!=1)return false;continue;}
        qint64 pts,n,d,epoch=0;
        constexpr qint64 maxJsonInt=9007199254740991LL, maxInt=std::numeric_limits<qint64>::max();
        if(t.value("status")!="exact"||t.size()!=(t.contains("epoch")?5:4)||
           !MultimodalEvidence::number(t.value("pts"),pts,maxJsonInt)||
           !MultimodalEvidence::number(t.value("timeBaseNumerator"),n,maxJsonInt)||!n||
           !MultimodalEvidence::number(t.value("timeBaseDenominator"),d,maxJsonInt)||!d||
           (t.contains("epoch")&&!MultimodalEvidence::number(t.value("epoch"),epoch,maxJsonInt))||epoch||
           pts>maxInt/n/1000||pts*n*1000/d!=at)return false;
    }
    return true;
}
} // namespace

QJsonObject Studio::manualUnderstandingBasis(const QJsonObject &asset,const QString &pid,const QString &mid,
                                              const QString &cid,const QString &selected) const {
    if(!sourceUnderstandingEnabled()||asset.value("kind")!="video"||!Edit::isImportedAsset(asset))return {};
    const auto route=understandingRoute(db.get("connections",cid),selected);
    if(route.isEmpty())return {};
    const auto assetId=asset.value("id").toString();
    const auto actual=db.get("documents",pid);
    QJsonObject persisted;
    int visibleIds=0,visibleMatches=0,persistedMatches=0;
    for(const auto &v:current.value("assets").toArray())
        if(v.toObject().value("id")==assetId){++visibleIds;if(v.toObject()==asset)++visibleMatches;}
    for(const auto &v:actual.value("assets").toArray())
        if(v.toObject().value("id")==assetId){++persistedMatches;persisted=v.toObject();}
    // Preview proxy preparation adds derived state to current.assets only.
    // Compare the actual selected row, ignoring only known transient proxy
    // fields; freeze the entire persisted row for each later source check.
    const auto sourceRow=[](QJsonObject row){
        for(const auto &key:{"proxyPath","proxyError","proxyState"})row.remove(key);
        return row;
    };
    require(!assetId.isEmpty()&&actual.value("id")==pid&&current.value("id")==pid&&
        actual.value("revision")==current.value("revision")&&visibleIds==1&&visibleMatches==1&&persistedMatches==1&&
        Edit::isImportedAsset(persisted)&&persisted.value("kind")=="video"&&sourceRow(asset)==sourceRow(persisted),
        "素材范围待核对，请重新选择。");
    const auto path=persisted.value("path").toString();
    QJsonObject basis{{"version",1},{"projectId",pid},{"owner",mid},{"assetId",assetId},
        {"assetHash",SourceUnderstanding::hash(persisted)},{"revision",actual.value("revision")},
        {"signature",analysisFileSignature(path)},{"stamp",SourceAudioCache::strongFileStamp(path)},{"route",route}};
    // Only this explicit native re-identify action can freeze a clock scope;
    // no automatic queue, provider reply or import silently authorizes one.
    const auto clockRuntime=SourceClock16::configured();
    if(!clockRuntime.isEmpty())basis["sourceClock16RuntimeFingerprint"]=clockRuntime;
    return basis;
}

namespace C = SourceUnderstandingCatalog;
namespace {
QJsonObject queueSummary(const QJsonObject &state,bool budgetStopped=false){
    int complete=0,partial=0,unknown=0,unsupported=0,remaining=0;
    const auto items=state.value("items").toObject();
    for(auto it=items.constBegin();it!=items.constEnd();++it){
        const auto kind=it.value().toObject().value("state").toString();
        if(kind=="complete")++complete;
        else if(kind=="partial")++partial;
        else if(kind.startsWith("unsupported_"))++unsupported;
        else if(kind=="queued"||kind=="ready"||kind=="running"||kind=="budget_deferred")++remaining;
        else ++unknown;
    }
    return {{"complete",complete},{"partial",partial},{"unknown",unknown},{"unsupported",unsupported},
        {"remaining",remaining},{"budgetStopped",budgetStopped}};
}
bool localKindsEnabled(){return qEnvironmentVariableIntValue("ANTCUT_SOURCE_UNDERSTANDING_LOCAL_KINDS_ENABLE")==1;}
QJsonObject queueConsent(const QJsonObject &route,bool local=false,bool allow48=true) {
    const auto policy=C::hash({{"version",1},{"kind","whole_short_video"},{"sampling","adaptive_v1"},
        {"threads",QThread::idealThreadCount()},{"memory",QString::number(understandingPhysicalMemoryBytes())}});
    QJsonObject consent{{"version",1},{"mode","all_imported"},{"remoteVisual",true},{"localSpeech",true},{"refresh",false},
        {"samplingPolicyFingerprint",policy},{"configurationFingerprint",C::hash(route)},
        {"chunkMs",600000},{"budget",QJsonObject{{"assets",64},{"chunks",64},{"frames",1280},
            {"remotePosts",1024},{"sourceMs",38400000},{"sourceBytes",C::maxSourceBytes}}}};
    if(local){
        consent["version"]=2;
        auto kinds=QJsonArray{"audio_wav","subtitle_srt"};
        const auto runtime=allow48?Source48QueueProof::configuredFingerprint():QString{};
        if(!runtime.isEmpty()){kinds.append("audio_wav48");consent["audio48RuntimeFingerprint"]=runtime;}
        consent["localKinds"]=kinds;
    }
    return consent;
}
}
void Studio::reidentifyAllSource(bool approve) { requestSourceUnderstandingQueue({},approve); }
void Studio::resumeSourceUnderstanding(const QString &queueId,bool approve) { if(!queueId.isEmpty())requestSourceUnderstandingQueue(queueId,approve); }
QJsonObject Studio::sourceRecognitionRequestSnapshot(const QString &queueId,const QString&selectionHash,bool ordinary) const{
    if((!ordinary&&!sourceUnderstandingEnabled())||shuttingDown||(ordinary&&selectionHash.isEmpty())||
       (!selectionHash.isEmpty()&&(!C::fingerprint(selectionHash)||!queueId.isEmpty())))return {};
    const auto pid=current.value("id").toString(),cid=activeConnectionId(),selected=chatModel(cid,false,pid);
    if(!selectionHash.isEmpty()&&db.get("paused",pid).value("value").toBool())return {};
    const auto doc=db.get("documents",pid),route=understandingRoute(db.get("connections",cid),selected),basis=C::ownerBasisFor(doc);
    if(pid.isEmpty()||pid=="home"||route.isEmpty()||basis.isEmpty()||
       current.value("revision")!=doc.value("revision"))return {};
    auto consent=queueConsent(route,ordinary||localKindsEnabled(),!ordinary);
    if(!selectionHash.isEmpty())consent=C::scopeSelectedConsent(consent,selectionHash);
    QJsonObject snapshot{{"project",pid},{"revision",doc.value("revision")},{"basis",basis},{"route",route},
        {"consent",consent},{"queue",queueId}};
    if(ordinary){
        const auto pinned=prefs.value("editorProjectRoutes").toObject().value(pid).toObject().value("connectionId").toString();
        const auto registered=db.get("connections",cid);
        const auto finalURL=SourceUnderstandingPlanProof::ordinaryRecognitionDestination(registered.value("endpoint").toString());
        static const QRegularExpression modelId("^[A-Za-z0-9._:/-]{1,128}$");
        if(finalURL.isEmpty()||(!pinned.isEmpty()&&pinned!=cid)||!registered.value("hasKey").toBool()||
           !modelId.match(selected).hasMatch()||!modelId.match(route.value("visionModel").toString()).hasMatch())return {};
        snapshot["nativeEntry"]=1;snapshot["finalVisualEndpoint"]=finalURL;
    }
    if(!queueId.isEmpty()){
        if(!db.get(C::selectedQueueSpace,queueId).isEmpty())return {};
        const auto m=C::manifest(const_cast<Store&>(db),queueId),s=C::state(const_cast<Store&>(db),queueId);
        const auto original=db.get("chat/"+pid,m.value("owner").toString());
        const auto frozen=SourceRecognitionView::frozenSources(db,pid,m.value("owner").toString());
        const auto selectedQueue=SourceRecognitionView::currentQueue(const_cast<Store&>(db),pid);
        if(selectedQueue.key!=queueId||selectedQueue.active||selectedQueue.job.value("sourceRecognitionOwnerStale")==true||
           m.value("project")!=pid||m.value("consent")!=consent||s.value("runAllowed")!=false||
           original.value("sourceRecognitionUiVersion")!=1||
           frozen.isEmpty()||
           !C::manifestCurrent(const_cast<Store&>(db),m,{pid,m.value("owner").toString(),
                doc.value("revision").toInteger(-1),consent,[]{return true;}}))return {};
        snapshot["generation"]=s.value("generation");
        snapshot["priorSources"]=frozen;
    }
    return snapshot;
}
QJsonObject Studio::selectedRecognitionConnection(const QJsonObject&snapshot)const{
    try{
        const auto route=snapshot.value("route").toObject();
        const auto cid=route.value("connectionId").toString();
        if(!C::id(cid))return {};
        const auto effective=connectionConfig(cid);
        const auto endpoint=route.value("endpoint").toString();
        const QUrl url(endpoint,QUrl::StrictMode);
        // Same registry provider and endpoint as recognitionRoute; no
        // fallback connection, URL query or embedded credential.
        if(effective.value("id")!=cid||effective.value("kind")!="api"||
           effective.value("authMode")=="official"||!url.isValid()||
           route!=understandingRoute(db.get("connections",cid),route.value("selectedModel").toString())||
           url!=QUrl(effective.value("endpoint").toString(),QUrl::StrictMode))return {};
        QJsonObject pinned{{"kind","api"},{"endpoint",endpoint},{"model",route.value("selectedModel")},
            {"vision",true},{"visionModel",route.value("visionModel")}};
        if(effective.contains("apiKey"))pinned["apiKey"]=effective.value("apiKey");
        if(snapshot.value("nativeEntry")==1){
            const auto reg=db.get("connections",cid);
            const auto finalURL=SourceUnderstandingPlanProof::ordinaryRecognitionDestination(reg.value("endpoint").toString());
            if(finalURL.isEmpty()||snapshot.value("finalVisualEndpoint")!=finalURL||
               SourceUnderstandingPlanProof::ordinaryRecognitionDestination(effective.value("endpoint").toString())!=finalURL||
               pinned.value("apiKey").toString().isEmpty())return {};
            pinned["endpoint"]=finalURL;pinned["ordinaryVisual"]=true;
        }
        return pinned;
    }catch(...){return {};}
}
bool Studio::selectedRecognitionContextCurrent(const SelectedRecognitionContext&context)const{
    try{
        const auto h=context.snapshot.value("consent").toObject().value("selectedImportedHash").toString();
        const auto pid=context.snapshot.value("project").toString();const auto revision=context.snapshot.value("revision").toInteger(-1);
        return !context.connection.isEmpty()&&!h.isEmpty()&&C::id(pid)&&
            (!context.ordinary||AudioTiming::installedSelectionRuntime(helperPath()))&&
            !C::actualDocument(const_cast<Store&>(db),pid,revision).isEmpty()&&
            sourceRecognitionRequestSnapshot({},h,context.ordinary)==context.snapshot&&
            selectedRecognitionConnection(context.snapshot)==context.connection;
    }catch(...){return false;}
}
QJsonObject Studio::selectedRecognitionJobIdentity(const QJsonObject&job){
    // Only presentation and the active asset are mutable while this job is live.
    return without(job,{"status","phase","progress","updatedAt","analysisAssetId"});
}
bool Studio::selectedRecognitionCurrent(const QString&mid,const QString&queue,const QString&id,const QString&asset)const{
    const auto&r=selectedRecognition;
    if(mid.isEmpty()||r.owner!=mid||queue.isEmpty()||r.queue!=queue||r.job!=id||
       !r.epoch||r.epoch!=selectedRecognitionEpoch||!selectedRecognitionContextCurrent(r.context))return false;
    auto&store=const_cast<Store&>(db);
    const auto pid=r.context.snapshot.value("project").toString();
    const auto owner=db.get("chat/"+pid,mid),m=C::manifest(store,queue),s=C::state(store,queue);
    const auto doc=db.get("documents",pid),consent=r.context.snapshot.value("consent").toObject();
    if((r.context.ordinary&&(owner.value("sourceRecognitionEntryOrigin")!=1||
        db.get("sourceRecognitionManager/v1/entryOrigin",mid)!=C::selectedOrigin(pid,mid,owner.value("analysisRequest"))))||
       owner.value("status")!=(id.isEmpty()?"pending":"running")||without(owner,{"status"})!=r.ownerRow||
       owner.value("sourceUnderstandingQueue")!=queue||m.value("owner")!=mid||s.value("activeOwner")!=mid||
       s.value("runAllowed")!=true||!C::manifestCurrent(store,m,{pid,mid,doc.value("revision").toInteger(-1),consent,[]{return true;}})||
       s.value("items").toObject().keys()!=r.sources.keys()||m.value("assets").toObject().keys()!=r.sources.keys()||
       SourceRecognitionView::frozenSources(db,pid,mid)!=r.sources||
       !SourceRecognitionView::stampsValid(doc,r.sources,consent.value("selectedImportedHash").toString(),r.context.ordinary)||
       (!asset.isEmpty()&&(!r.sources.contains(asset)||C::item(s,asset).isEmpty())))return false;
    if(id.isEmpty())return !r.ownerRow.isEmpty();
    const auto j=db.get("jobs",id);
    return j.value("id")==id&&C::selectedJobBound(db,j)&&db.get("jobHeads",id)==jobSummary(j)&&
        selectedRecognitionJobIdentity(j)==r.jobIdentity&&
        (j.value("status")=="queued"||j.value("status")=="running")&&epochs.value(id)==r.jobEpoch&&
        (asset.isEmpty()||(j.value("status")=="running"&&activeJobs.contains(id)&&j.value("analysisAssetId")==asset))&&
        ProjectRoute::jobValid(db,j)&&normalRoleWorkerReservation(id)==8;
}
bool Studio::selectedRecognitionPhysicalCurrent()const{
    const auto&r=selectedRecognition;
    const auto doc=db.get("documents",r.context.snapshot.value("project").toString());
    if(r.sources.isEmpty())return false;
    for(auto it=r.sources.constBegin();it!=r.sources.constEnd();++it){
        const auto row=C::assetRow(doc,it.key()),f=it.value().toObject();
        const auto path=row.value("path").toString(),first=SourceAudioCache::strongFileStamp(path);
        const QFileInfo info(path);
        if(row.isEmpty()||!info.isAbsolute()||info.isSymLink()||info.size()!=row.value("size").toInteger(-1)||
           first.isEmpty()||first!=f.value("stamp").toString()||analysisFileSignature(path)!=f.value("signature").toString()||
           first!=SourceAudioCache::strongFileStamp(path))return false;
    }
    return true;
}
void Studio::retireSelectedRecognition(const QString&owner){
    if(owner.isEmpty()||selectedRecognition.owner!=owner)return;
    selectedRecognition={};
    ++selectedRecognitionEpoch;
}
void Studio::observeSelectedRecognition(bool force){
    if(selectedRecognitionPreview.snapshot.isEmpty()&&selectedRecognition.owner.isEmpty())return;
    if(!selectedRecognitionPreview.snapshot.isEmpty()&&
       (force||!selectedRecognitionContextCurrent(selectedRecognitionPreview))){
        const bool ordinary=selectedRecognitionPreview.ordinary;
        selectedRecognitionPreview={};++selectedRecognitionEpoch;
        if(entryReadCancel)entryReadCancel->store(true);
        entryReadCancel.reset();entryCycle.clear();
        ++sourceRecognitionPreviewEpoch;
        sourceRecognitionPrepared=ordinary?QJsonObject{}:QJsonObject{{"state","stale"}};
        QTimer::singleShot(0,this,[this]{if(!shuttingDown)emit sourceRecognitionChanged();});
    }
    const auto&r=selectedRecognition;
    if(r.owner.isEmpty())return;
    if(!force){
        try{
            if(r.queue.isEmpty()?selectedRecognitionContextCurrent(r.context):selectedRecognitionCurrent(r.owner,r.queue,r.job))return;
        }catch(...){}
    }
    const auto owner=r.owner,id=r.job;
    retireSelectedRecognition(owner);
    // Retire source IO and the actual worker before other receivers can
    // synchronously restore the old route. Durable cleanup is local-only.
    if(!id.isEmpty()){
        ++epochs[id];activeJobs.remove(id);
        if(const auto token=sourceAudioCancels.take(id))token->store(true);
        if(auto worker=workers.take(id))worker->kill();
    }
    if(!shuttingDown)QTimer::singleShot(0,this,[this,owner,id]{safe([&]{stopSelectedRecognition(owner,id);});});
}
bool Studio::selectedRecognitionWorkerCurrent(const QString&id,const QJsonObject&request,
    const std::shared_ptr<SelectedRecognitionPhase>&phase,bool handoff){
    auto&r=selectedRecognition;
    if(!phase||r.phase!=phase||phase->sent||phase->epoch!=r.epoch||phase->job!=id||
       !selectedRecognitionCurrent(phase->owner,phase->queue,id,phase->asset)||
       !phase->current||!phase->current()||!selectedRecognitionPhysicalCurrent()||
       request.value("connection")!=r.context.connection||without(request,{"connection"})!=phase->body||
       request.value("op")!="analyze"||request.value("assetKind")!="video"||request.value("sourceStudy")!=false||
       request.value("multimodalEvidenceVersion")!=1||
       !C::exactKeys(request,{"op","multimodalEvidenceVersion","path","assetKind","sourceRanges","durationMs","sourceStudy","sampling","sourceKey","cacheDir","connection"}))return false;
    const auto connection=request.value("connection").toObject();
    if(r.context.ordinary){
        const auto snap=r.context.snapshot,route=snap.value("route").toObject();
        const auto finalURL=snap.value("finalVisualEndpoint").toString();
        if(snap.value("nativeEntry")!=1||finalURL.isEmpty()||connection.value("ordinaryVisual")!=true||
           connection.value("endpoint")!=finalURL||connection.value("visionModel")!=route.value("visionModel")||
           connection.value("kind")!="api"||connection.value("vision")!=true)return false;
    }else if(connection.contains("ordinaryVisual"))return false;
    if(handoff)phase->sent=true;
    return true;
}
void Studio::stopSelectedRecognition(const QString&requestedOwner,const QString&requestedJob,bool notify){
    const auto id=requestedJob.isEmpty()&&selectedRecognition.owner==requestedOwner?selectedRecognition.job:requestedJob;
    auto job=id.isEmpty()?QJsonObject{}:db.get("jobs",id);
    const auto mint=db.get(C::selectedJobSpace,id);
    const auto owner=mint.value("owner").toString(requestedOwner);
    const auto origin=db.get(C::selectedOriginSpace,owner);
    const auto pid=origin.value("project").toString();
    const auto row=db.get("chat/"+pid,owner);
    const bool own=C::id(owner)&&C::id(pid)&&!origin.value("request").toObject().isEmpty()&&
        origin==C::selectedOrigin(pid,owner,origin.value("request"));
    const auto queue=mint.value("queue").toString(row.value("sourceUnderstandingQueue").toString());
    const bool selectedJob=C::id(id)&&!job.isEmpty()&&(C::selectedJobReserved(db,id,job)||
        C::selectedJobReserved(db,id,db.get("jobHeads",id)));
    if(!own&&!selectedJob)return;
    const bool trace=own&&selectedJob&&row.value("sourceRecognitionEntryOrigin")==1&&
        row.value("sourceRecognitionUiVersion")==1;
    QElapsedTimer stopElapsed;
    const auto startedUtcMs=trace?QDateTime::currentMSecsSinceEpoch():qint64{};
    if(trace)stopElapsed.start();
    bool workerKillIssued=false,tokenCancelled=false,queueCleanupFailed=false;
    qint64 cancelAtNs=0;
    if(selectedRecognition.owner==owner)retireSelectedRecognition(owner);
    if(selectedJob){
        ++epochs[id];activeJobs.remove(id);
        if(const auto token=sourceAudioCancels.take(id)){token->store(true);tokenCancelled=true;}
        if(auto worker=workers.take(id)){worker->kill();workerKillIssued=true;}
        if(auto worker=cliWorkers.take(id)){worker->kill();workerKillIssued=true;}
        if(trace)cancelAtNs=stopElapsed.nsecsElapsed();
        releaseSourceAnalysis(id);
    }
    if(own&&row.value("status")!="done"){
        const auto stopQueue=[&](const QString&key){
            if(!C::fingerprint(key)||db.get(C::selectedQueueSpace,key)!=C::selectedQueueOrigin(pid,owner,key,origin.value("request")))return;
            const auto state=C::state(db,key);
            if(state.value("runAllowed")==true&&state.value("activeOwner")==owner)
                C::recoverCold(db,key,state.value("generation").toInteger(-1),"cancelled");
        };
        try{
            if(queue=="not_committed"){
                for(auto v:db.list(C::queueSpace)){
                    const auto s=v.toObject();
                    if(s.value("activeOwner")==owner)stopQueue(s.value("manifest").toString());
                }
            }else stopQueue(queue);
        }catch(...){
            queueCleanupFailed=true;
            Diagnostics::record("source_recognition.selected_recovery",{{"reason","queue_recovery_failed"}},Diagnostics::Level::Warning);
        }
    }
    const auto queuePhaseAtNs=trace?stopElapsed.nsecsElapsed():qint64{};
    const auto state=job.value("status").toString();
    const bool jobPending=selectedJob&&QStringList{"pending","queued","running","paused","awaiting_input","awaiting_confirmation"}.contains(state);
    const bool ownerPending=own&&row.value("id")==owner&&QStringList{"pending","queued","running"}.contains(row.value("status").toString());
    if(!jobPending&&!ownerPending)return;
    db.transaction([&]{
        if(jobPending){
            job["id"]=id;job["status"]="cancelled";job["phase"]="请重新确认素材";
            job["wantsExport"]=false;job["updatedAt"]=nowISO();
            db.put("jobs",id,job);db.put("jobHeads",id,jobSummary(job));
        }
        if(ownerPending)setMessageStatus(pid,owner,"stopped");
    });
    const auto jobPersistedAtNs=trace?stopElapsed.nsecsElapsed():qint64{};
    Diagnostics::record("source_recognition.selected_stopped",{{"jobId",Diagnostics::id(id)},{"projectId",Diagnostics::id(pid)}});
    // Capture phase offsets before logging; never block the revoke-to-commit path with a new log write.
    if(trace)Diagnostics::record("source_recognition.entry_stop_timing",{{"jobId",Diagnostics::id(id)},
        {"projectId",Diagnostics::id(pid)},{"startedUtcMs",startedUtcMs},{"cancelIssuedAtNs",cancelAtNs},
        {"queuePhaseEndedAtNs",queuePhaseAtNs},{"jobPersistedAtNs",jobPersistedAtNs},
        {"workerKillIssued",workerKillIssued},{"tokenCancelled",tokenCancelled},{"queueCleanupFailed",queueCleanupFailed}});
    if(notify&&!shuttingDown){
        emit conversationChanged();emit jobsChanged();emit sourceRecognitionChanged();
        QTimer::singleShot(0,this,[this,pid]{safe([&]{pump();if(!pid.isEmpty())dispatchNext(pid);});});
    }
}
void Studio::finishSelectedRecognition(const QString&id,const QJsonObject&summary){
    const auto mid=selectedRecognition.owner,queue=selectedRecognition.queue;
    const auto selectedCount=selectedRecognition.sources.size();
    auto job=db.get("jobs",id);const auto pid=job.value("projectId").toString();
    if(!activeJobs.contains(id)||workers.contains(id)||sourceAudioCancels.contains(id)||
       !selectedRecognitionCurrent(mid,queue,id)||!selectedRecognitionPhysicalCurrent()){
        stopSelectedRecognition(mid,id);return;
    }
    try{
        db.transaction([&]{
            auto state=C::state(db,queue);
            require(selectedRecognitionCurrent(mid,queue,id)&&selectedRecognitionPhysicalCurrent()&&
                summary==queueSummary(state)&&summary.value("remaining")==0,"素材识别授权已变化。");
            for(auto v:state.value("items").toObject()){
                const auto item=v.toObject();
                require(item.value("state")!="running"&&!item.contains("localBinding"),"素材识别授权已变化。");
                for(auto chunk:item.value("chunks").toArray())
                    require(chunk.toObject().value("state")!="running","素材识别授权已变化。");
            }
            state["runAllowed"]=false;
            C::bump(db,queue,state);
            job["status"]="completed";job["phase"]="素材识别已结束";job["progress"]=1;
            job["updatedAt"]=nowISO();job["sourceRecognitionSummary"]=summary;
            const auto seal=C::selectedCompletionSeal(job,state);
            require(!seal.isEmpty()&&db.get(C::selectedCompletedSpace,id).isEmpty(),"素材识别授权已变化。");
            db.put(C::selectedCompletedSpace,id,seal);
            db.put("jobs",id,job);db.put("jobHeads",id,jobSummary(job));
            auto owner=db.get("chat/"+pid,mid);owner["status"]="done";db.put("chat/"+pid,mid,owner);
        });
    }catch(...){stopSelectedRecognition(mid,id);return;}
    activeJobs.remove(id);releaseSourceAnalysis(id);
    Diagnostics::record("source_recognition.selected_completed",{{"jobId",Diagnostics::id(id)},{"projectId",Diagnostics::id(pid)},
        {"complete",summary.value("complete")},{"partial",summary.value("partial")},{"unknown",summary.value("unknown")},
        {"unsupported",summary.value("unsupported")}});
    // Queue states describe processing, not observation coverage or accuracy.
    QString reply=QStringLiteral("本批处理结束");
    qint64 complete,partial,unknown,unsupported;
    if(C::n(summary.value("complete"),complete,C::maxAssets)&&C::n(summary.value("partial"),partial,C::maxAssets)&&
       C::n(summary.value("unknown"),unknown,C::maxAssets)&&C::n(summary.value("unsupported"),unsupported,C::maxAssets)&&
       selectedCount>0&&selectedCount<=C::maxAssets&&complete+partial+unknown+unsupported==selectedCount){
        reply+=QStringLiteral("，共 %1 项").arg(selectedCount);
        if(partial>0)reply+=QStringLiteral("，%1 项部分处理").arg(partial);
        if(unknown+unsupported>0)reply+=QStringLiteral("，%1 项未形成结果").arg(unknown+unsupported);
    }
    say(pid,reply+QStringLiteral("。视频画面仅抽帧，画面与原声需复核。"),job);
    emit conversationChanged();emit jobsChanged();emit sourceRecognitionChanged();
    QTimer::singleShot(0,this,[this,pid]{safe([&]{pump();dispatchNext(pid);});});
}
void Studio::requestSourceUnderstandingQueue(const QString &queueId,bool approve,const QJsonObject &uiProof,bool ordinary) {
    if(!approve||(!ordinary&&!sourceUnderstandingEnabled()))return;
    safe([&]{
        const bool compose=uiProof.value("compose")==true;
        const bool scoped=uiProof.contains("selectedImportedHash");
        if(ordinary&&(!scoped||compose||entryCycle.isEmpty()||sourceRecognitionPrepared.value("state")!="confirming"))return;
        const auto selectionHash=uiProof.value("selectedImportedHash").toString();
        if(!scoped&&(!selectedRecognition.owner.isEmpty()||!selectedRecognitionPreview.snapshot.isEmpty()))return;
        // A live W62C popup exclusively owns its paired confirmation.
        // An unrelated standalone control cannot replace its queue/grant.
        if(!compose&&normalRoleUiOwnsPending())return;
        if(compose)require(sourceComposeCurrent()&&queueId.isEmpty()&&!sourceComposeContinuation.contains("child")&&
            uiProof.value("snapshot")==sourceComposeContinuation.value("snapshot"),"剪辑识别授权已变化。");
        else if(!sourceComposeContinuation.isEmpty()){
            if(scoped)return;
            cancelSourceCompose();
        }
        const auto pid=current.value("id").toString(),mid=newId(),cid=activeConnectionId(),selected=chatModel(cid,false,pid);
        const auto doc=db.get("documents",pid),route=understandingRoute(db.get("connections",cid),selected),basis=C::ownerBasisFor(doc);
        require(pid!="home"&&!pid.isEmpty()&&!route.isEmpty()&&!basis.isEmpty()&&
            current.value("revision")==doc.value("revision"),"请选择当前项目与视觉模型。");
        if(!uiProof.isEmpty())require(!db.get("paused",pid).value("value").toBool(),"队列已暂停，请先继续。");
        auto consent=queueConsent(route,localKindsEnabled()&&!uiProof.isEmpty(),!ordinary);
        const auto snapshot=uiProof.value("snapshot").toObject(),sources=uiProof.value("sources").toObject();
        SelectedRecognitionContext scopeContext;
        if(scoped){
            scopeContext=std::exchange(selectedRecognitionPreview,SelectedRecognitionContext{});
            require(!compose&&queueId.isEmpty()&&selectedRecognition.owner.isEmpty()&&
                C::exactKeys(uiProof,{"snapshot","sources","selectedImportedHash"})&&C::fingerprint(selectionHash)&&
                scopeContext.ordinary==ordinary&&scopeContext.snapshot==snapshot&&selectedRecognitionContextCurrent(scopeContext),"素材识别授权已变化。");
            consent=C::scopeSelectedConsent(consent,selectionHash);
            if(ordinary)consent=snapshot.value("consent").toObject();
        }
        if(!uiProof.isEmpty()){
            require(!busy()&&!snapshot.isEmpty()&&sourceRecognitionRequestSnapshot(queueId,selectionHash,ordinary)==snapshot&&
                SourceRecognitionView::stampsValid(doc,sources,selectionHash,ordinary)&&
                (queueId.isEmpty()||snapshot.value("priorSources")==sources),
                "识别范围已变化。");
            require(!SourceRecognitionView::currentQueue(db,pid).active,"素材识别正在运行。");
        }
        const bool paired=compose&&!normalRoleJob.isEmpty()&&sourceComposeContinuation.value("job")==normalRoleJob;
        if(paired)require(normalRolePendingCurrent()&&sourceComposeContinuation.value("dialogOpened")==true&&
            !uiProof.isEmpty()&&queueId.isEmpty(),"需要当前素材识别授权。");
        const auto revision=doc.value("revision").toInteger(-1);
        QJsonObject m{{"id",mid},{"role","user"},{"status","pending"},{"text","识别全部素材"},{"createdAt",nowISO()},
            {"analysisOnly",true},{"sourceUnderstandingQueue","not_committed"},{"analysisRequest",QJsonObject{{"allImported",true}}},{"connectionId",cid},
            {"requestedModel",selected},{"sourceUnderstandingConsent",consent},{"sourceUnderstandingBasis",basis}};
        if(!uiProof.isEmpty()){
            // Only a version marker in chat. Source metadata stays in a
            // dedicated private space, never a generic history field.
            m["sourceRecognitionUiVersion"]=1;
        }
        if(scoped){
            m["sourceRecognitionSelectedVersion"]=1;m["text"]=C::selectedText;m["analysisRequest"]=C::selectedRequest(consent);
            if(ordinary)m["sourceRecognitionEntryOrigin"]=1;
            require(!m.value("analysisRequest").toObject().isEmpty(),"素材识别授权已变化。");
            selectedRecognition.context=std::move(scopeContext);
            selectedRecognition.sources=sources;selectedRecognition.owner=mid;
            selectedRecognition.epoch=++selectedRecognitionEpoch;
        }
        const auto selectedEpoch=scoped?selectedRecognition.epoch:quint64{};
        qint64 generation=-1;
        if(!queueId.isEmpty()){
            const auto s=C::state(db,queueId),manifest=C::manifest(db,queueId);
            require(manifest.value("project")==pid&&manifest.value("consent")==consent&&s.value("runAllowed")==false,
                "识别范围已变化。");
            generation=s.value("generation").toInteger(-1);
            m["sourceUnderstandingResume"]=QJsonObject{{"queueId",queueId},{"generation",generation}};
        }
        const auto currentOwner=[this,pid,mid,cid,selected,route,basis,selectedEpoch]{
            if(selectedEpoch&&(selectedRecognition.owner!=mid||selectedRecognitionEpoch!=selectedEpoch||
               !selectedRecognitionContextCurrent(selectedRecognition.context)||!selectedRecognitionPhysicalCurrent()))return false;
            return !shuttingDown&&((selectedEpoch&&selectedRecognition.context.ordinary)||sourceUnderstandingEnabled())&&current.value("id")==pid&&
                activeConnectionId()==cid&&chatModel(cid,false,pid)==selected&&
                understandingRoute(db.get("connections",cid),selected)==route&&C::ownerBasisFor(db.get("documents",pid))==basis;
        };
        try{
        if(uiProof.isEmpty())recordMessage(pid,m);
        else db.transaction([&]{
            if(paired){
                require(normalRolePendingCurrent(),"素材识别授权已变化。");
                // Before even a pending owner is durable, install a permanent
                // deny latch keyed by that actual owner; never a resume token.
                db.put("normalDraftRoleHandoff/v1/childOrigin",mid,{{"project",pid},{"parent",normalRoleJob},{"child",mid}});
            }
            if(scoped){
                require(currentOwner()&&db.get(C::selectedOriginSpace,mid).isEmpty(),"素材识别授权已变化。");
                db.put(C::selectedOriginSpace,mid,C::selectedOrigin(pid,mid,m.value("analysisRequest")));
                if(ordinary)db.put("sourceRecognitionManager/v1/entryOrigin",mid,C::selectedOrigin(pid,mid,m.value("analysisRequest")));
            }
            recordMessage(pid,m);SourceRecognitionView::freezeSources(db,pid,mid,sources);
        });
        const C::OwnerPermit owner{pid,mid,revision,consent,currentOwner};
        QString key;
        try{
            if(scoped)key=C::createSelectedImported(db,owner,sources.keys());
            else if(queueId.isEmpty())key=C::createAllImported(db,owner);
            else if(C::resume(db,queueId,owner,generation))key=queueId;
        }catch(...){setMessageStatus(pid,mid,"stopped");throw;}
        if(key.isEmpty()){setMessageStatus(pid,mid,"stopped");require(false,"无法建立素材识别任务。");}
        m["sourceUnderstandingQueue"]=key;
        db.transaction([&]{
            require(!scoped||currentOwner(),"素材识别授权已变化。");
            recordMessage(pid,m);
            if(!scoped)SourceRecognitionView::remember(db,pid,key);
        });
        if(scoped){selectedRecognition.queue=key;selectedRecognition.ownerRow=without(m,{"status"});}
        }catch(...){
            if(scoped){retireSelectedRecognition(mid);stopSelectedRecognition(mid,{},false);}
            throw;
        }
        const auto key=m.value("sourceUnderstandingQueue").toString();
        if(compose){
            // The child identity is never a durable edit grant. Bind before
            // dispatch; completion may continue only this process-local parent.
            if(paired&&!bindNormalRoleChild(mid,key)){
                pauseSourceUnderstandingQueue({{"projectId",pid},{"messageId",mid},{"sourceUnderstandingQueue",key}},true);
                setMessageStatus(pid,mid,"stopped");cancelSourceCompose(false);return;
            }
            sourceComposeContinuation["child"]=mid;sourceComposeContinuation["queue"]=key;
        }
        // Mint before any synchronous notification can race the owner into
        // another dispatcher. The mint itself rebinds both actual rows.
        if(scoped){mintSelectedRecognitionJob(pid,m);return;}
        emit conversationChanged();emit sourceRecognitionChanged();dispatchNext(pid);
    });
}
void Studio::pauseSourceUnderstandingQueue(const QJsonObject &job,bool cancel) {
    // Local-only recovery for the crash gap between separate Store
    // transactions (queue minted, owner marker not yet linked).
    const auto key=job.value("sourceUnderstandingQueue").toString();
    const auto pause=[&](const QString &candidate){
        const auto s=C::state(db,candidate);
        const auto longSeal=db.get(LongSourceRecognition::originalEnvelopeSpace,candidate);
        if(job.contains("longSourceNativeVersion")||!longSeal.isEmpty()){
            const auto p=job.value("projectId").toString(job.value("sourceUnderstandingBasis").toObject().value("projectId").toString());
            const auto m=C::manifest(db,candidate),o=db.get("chat/"+p,job.value("messageId").toString());
            if(p.isEmpty()||!LongSourceRecognition::sealedBody(longSeal)||longSeal.value("project")!=p||
               m.value("project")!=p||o.value("id")!=job.value("messageId")||
               (o.value("sourceUnderstandingQueue")!=candidate&&o.value("sourceUnderstandingQueue")!="not_committed"))return;
        }
        if(!s.isEmpty()&&s.value("activeOwner")==job.value("messageId"))
            C::recoverCold(db,candidate,s.value("generation").toInteger(-1),cancel?"cancelled":"needs_owner_resume");
    };
    if(key=="not_committed"){
        for(auto v:db.list(C::queueSpace)){
            const auto s=v.toObject();
            if(s.value("activeOwner")==job.value("messageId"))pause(s.value("manifest").toString());
        }
    }else pause(key);
}
void Studio::beginSourceUnderstandingQueue(QJsonObject j) {
    if(j.contains("longSourceNativeVersion")||db.get("chat/"+j.value("projectId").toString(),j.value("messageId").toString()).contains("longSourceNativeVersion")||
       !db.get(LongSourceRecognition::originalEnvelopeSpace,j.value("sourceUnderstandingQueue").toString()).isEmpty()){
        failJob(j.value("id").toString(),"长视频识别授权待核对。");return;
    }
    const auto key=j.value("sourceUnderstandingQueue").toString(),pid=j.value("projectId").toString(),
        mid=j.value("messageId").toString(),id=j.value("id").toString(),cid=j.value("connectionId").toString(),
        selected=j.value("requestedModel").toString();
    const auto m=C::manifest(db,key),s=C::state(db,key),owner=db.get("chat/"+pid,mid),doc=db.get("documents",pid);
    const auto route=understandingRoute(db.get("connections",cid),selected);
    const bool scoped=C::selectedJobReserved(db,id,j)||C::selectedConsent(m.value("consent").toObject());
    auto expectedConsent=queueConsent(route,m.value("consent").toObject().value("version")==2&&localKindsEnabled());
    if(scoped){
        if(!selectedRecognitionCurrent(mid,key,id)||!selectedRecognitionPhysicalCurrent()){
            stopSelectedRecognition(mid,id);return;
        }
        expectedConsent=selectedRecognition.context.snapshot.value("consent").toObject();
    }
    if((!(scoped&&selectedRecognition.context.ordinary)&&!sourceUnderstandingEnabled())||m.value("project")!=pid||s.value("activeOwner")!=mid||s.value("runAllowed")!=true||
        owner.value("sourceUnderstandingQueue")!=key||owner.value("sourceUnderstandingConsent")!=expectedConsent||
        m.value("consent")!=owner.value("sourceUnderstandingConsent")||!C::manifestCurrent(db,m,
            {pid,mid,doc.value("revision").toInteger(-1),m.value("consent").toObject(),[]{return true;}})||
        route.isEmpty()||current.value("id")!=pid||activeConnectionId()!=cid||chatModel(cid,false,pid)!=selected){
        pauseSourceUnderstandingQueue(j,false);failJob(id,"识别范围已变化。");return;
    }
    if(sourceAudioCancels.contains(id))return;
    for(auto v:doc.value("assets").toArray()){
        const auto asset=v.toObject();const auto aid=asset.value("id").toString();const auto item=C::item(s,aid);
        if(item.value("state")!="ready"&&item.value("state")!="queued")continue;
        j["analysisAssetId"]=aid;
        if(scoped){
            if(!selectedRecognition.sources.contains(aid)||C::descriptor(m,aid).value("rowHash")!=C::hash(asset)){
                stopSelectedRecognition(mid,id);return;
            }
            updateJob(j);
            if(!selectedRecognitionCurrent(mid,key,id,aid)){stopSelectedRecognition(mid,id);return;}
        }
        if(C::localApproved(m.value("consent").toObject(),C::localKindFor(asset.value("kind").toString())))beginLocalSourceUnderstanding(j);
        else beginManualSourceUnderstanding(j);return;
    }
    const auto summary=queueSummary(s);
    if(scoped){finishSelectedRecognition(id,summary);return;}
    pauseSourceUnderstandingQueue(j,false);
    const auto normalOrigin=db.get("normalDraftRoleHandoff/v1/childJob",id);
    if(!normalOrigin.isEmpty()&&!sealNormalRoleCompletion(db.get("jobs",id),C::state(db,key),summary)){
        failJob(id,"素材识别完成状态已变化。");return;
    }
    j["reply"]=QString("完整处理 %1 项，部分 %2 项，待核对 %3 项。")
        .arg(summary.value("complete").toInt()).arg(summary.value("partial").toInt())
        .arg(summary.value("unknown").toInt()+summary.value("unsupported").toInt()+summary.value("remaining").toInt());
    j["sourceRecognitionSummary"]=summary;
    finishJob(j);
}

void Studio::beginLocalSourceUnderstanding(QJsonObject j) {
    namespace T=AuthoredTimedTextStore;
    const auto pid=j.value("projectId").toString(),mid=j.value("messageId").toString(),id=j.value("id").toString(),
        queue=j.value("sourceUnderstandingQueue").toString(),aid=j.value("analysisAssetId").toString(),
        cid=j.value("connectionId").toString(),selected=j.value("requestedModel").toString();
    const auto doc=db.get("documents",pid),row=C::assetRow(doc,aid),ownerRow=db.get("chat/"+pid,mid),
        consent=ownerRow.value("sourceUnderstandingConsent").toObject(),route=understandingRoute(db.get("connections",cid),selected);
    const auto frozen=SourceRecognitionView::frozenSources(db,pid,mid);
    const auto file=frozen.value(aid).toObject();
    const auto path=row.value("path").toString(),
        sig=file.value("signature").toString(),stamp=file.value("stamp").toString(),digest=row.value("contentId").toString();
    const auto kind=C::localKindFor(row.value("kind").toString()),hash=C::hash(row);
    const auto epoch=epochs.value(id);const auto revision=doc.value("revision").toInteger(-1);
    const auto generation=C::state(db,queue).value("generation").toInteger(-1);
    const auto token=std::make_shared<std::atomic_bool>(false);
    const auto cancelled=[token,shutdown=appShutdown]{return token->load()||shutdown->load();};
    const auto physical=[path,sig,stamp,cancelled]{
        return !cancelled()&&!sig.isEmpty()&&!stamp.isEmpty()&&analysisFileSignature(path)==sig&&SourceAudioCache::strongFileStamp(path)==stamp;
    };
    const bool scoped=C::selectedJobReserved(db,id,j);
    const auto request=scoped?C::selectedRequest(consent):QJsonObject{{"allImported",true}};
    if(scoped&&(aid.isEmpty()||!selectedRecognitionCurrent(mid,queue,id,aid))){stopSelectedRecognition(mid,id);return;}
    const bool pairedChild=id==normalRoleChildJob&&!normalRoleChildJob.isEmpty();
    const auto live=[this,pid,mid,id,queue,aid,cid,selected,epoch,revision,consent,route,row,frozen,token,pairedChild,scoped,request]{
        if(scoped&&!selectedRecognitionCurrent(mid,queue,id,aid))return false;
        if(pairedChild&&(id!=normalRoleChildJob||!normalRoleChildCurrent(mid,queue)))return false;
        const auto job=db.get("jobs",id),owner=db.get("chat/"+pid,mid),actual=db.get("documents",pid);
        return !shuttingDown&&((scoped&&selectedRecognition.context.ordinary)||(sourceUnderstandingEnabled()&&localKindsEnabled()))&&activeJobs.contains(id)&&
            epochs.value(id)==epoch&&sourceAudioCancels.value(id)==token&&current.value("id")==pid&&
            actual.value("revision").toInteger(-1)==revision&&C::assetRow(actual,aid)==row&&
            db.get("projects",pid).value("trashedAt").toString().isEmpty()&&
            job.value("status")=="running"&&job.value("stage")=="analyze"&&job.value("analysisOnly")==true&&
            job.value("adviceOnly")==true&&job.value("scope")==pid&&job.value("projectId")==pid&&
            job.value("messageId")==mid&&job.value("sourceUnderstandingQueue")==queue&&
            job.value("analysisAssetId")==aid&&!request.isEmpty()&&job.value("analysisRequest")==request&&
            !job.value("wantsExport").toBool()&&!job.value("requiresTimelineEdit").toBool()&&
            !job.value("manager").toBool()&&!job.value("batch").toBool()&&job.value("commands").toArray().isEmpty()&&
            job.value("sourcePaths").toArray().isEmpty()&&job.value("attachments").toArray().isEmpty()&&
            owner.value("role")=="user"&&owner.value("status")=="running"&&owner.value("analysisOnly")==true&&
            owner.value("sourceRecognitionUiVersion")==1&&owner.value("sourceUnderstandingQueue")==queue&&
            owner.value("sourceUnderstandingConsent")==consent&&owner.value("analysisRequest")==job.value("analysisRequest")&&
            owner.value("connectionId")==cid&&owner.value("requestedModel")==selected&&owner.value("text")==job.value("prompt")&&
            !frozen.isEmpty()&&SourceRecognitionView::frozenSources(db,pid,mid)==frozen&&
            ProjectRoute::jobValid(db,job)&&activeConnectionId()==cid&&chatModel(cid,false,pid)==selected&&
            !route.isEmpty()&&understandingRoute(db.get("connections",cid),selected)==route;
    };
    const C::OwnerPermit owner{pid,mid,revision,consent,live};
    const auto next=[this,id]{releaseSourceAnalysis(id);queueAdvance(id);};
    const auto stop=[this,id,mid,epoch,scoped](bool stale){
        if(!activeJobs.contains(id)||epochs.value(id)!=epoch)return;
        if(scoped){stopSelectedRecognition(mid,id);return;}
        auto job=db.get("jobs",id);
        if(stale){job["sourceRecognitionOwnerStale"]=true;updateJob(job);}
        pauseSourceUnderstandingQueue(job,false);failJob(id,stale?"原片已变化，请重新授权。":"素材识别未完成。");
    };
    sourceAudioCancels.insert(id,token);
    j["phase"]="核对本地素材";j["progress"]=.08;updateJob(j);
    if(!live()||!C::localApproved(consent,kind)||!physical()||file.size()!=2){stop(true);return;}
    const auto unavailable=[this,queue,owner,generation,aid,next,stop](const QString&reason){
        try {if(C::unsupported(db,queue,owner,generation,aid,reason)){next();return;}}catch(...){}
        stop(false);
    };
    if(!C::fingerprint(digest)||row.value("size").toInteger(-1)!=QFileInfo(path).size()||
       !QFileInfo(path).isAbsolute()||QFileInfo(path).isSymLink()){unavailable("source_unavailable");return;}
    struct Work {
        ManualUnderstandingWork audio;
        std::optional<T::PreparedRecognition> text;
        C::LocalLease lease;
        qint64 clock=0,textUnion=0,textCues=0;
        QString profile,probe,probeStamp,probeDigest,kind,runtime48Stamp;
        QJsonObject output,clock48,runtime48;
        QJsonArray nativeWindows48;
        std::optional<Source48QueueProof::Pins> pins48;
    };
    const auto work=std::make_shared<Work>();work->kind=kind;
    // Worker predicates never touch Store/Studio. A host-thread guard
    // retires the worker token when owner, route, project or epoch changes.
    auto *guard=new QTimer(this);guard->setInterval(120);
    connect(guard,&QTimer::timeout,this,[=]{
        if(cancelled()){guard->stop();guard->deleteLater();return;}
        const auto state=C::state(db,queue);
        const auto expected=work->lease?work->lease.generation:generation;
        if(!live()||!physical()||state.value("generation").toInteger(-1)!=expected||
            state.value("activeOwner")!=mid||state.value("runAllowed")!=true){
            token->store(true);guard->stop();guard->deleteLater();stop(true);
        }
    });
    guard->start();
    // Prepared text carries actual original + staged bytes and an exact grant
    // for the imminent lease generation; private grant is persisted only in
    // the final transaction, not in chat or document state.
    const auto textPermit=[=](std::function<bool()> current){
        return T::Permit{pid,aid,mid,hash,revision,quint64(generation+1),[current,cancelled]{
            return cancelled()?T::Currentness::Cancelled:current()?T::Currentness::Current:T::Currentness::Stale;
        }};
    };
    const auto isAudio=kind=="audio_wav";
    const auto bytes=row.value("size").toInteger(-1);
    work->probe=QFileInfo(AudioTiming::executable("ffprobe")).canonicalFilePath();
    const auto stagedCurrent=[=]{
        return physical()&&(!isAudio||(!work->audio.stagedStamp.isEmpty()&&
            SourceAudioCache::strongFileStamp(work->audio.staged)==work->audio.stagedStamp&&
            !work->probeStamp.isEmpty()&&SourceAudioCache::strongFileStamp(work->probe)==work->probeStamp&&
            (!work->pins48||(work->pins48->stampsCurrent([&]{return !cancelled();})&&
                (work->runtime48Stamp.isEmpty()||AudioTiming::canonicalSource48RuntimeStamp(work->pins48->ffmpeg)==work->runtime48Stamp)))));
    };
    auto *prepare=new QFutureWatcher<QString>(this);
    connect(prepare,&QFutureWatcherBase::finished,this,[=]{
        const auto error=prepare->result();prepare->deleteLater();
        if(cancelled()||!activeJobs.contains(id)||epochs.value(id)!=epoch)return;
        if(!live()||!physical()){stop(true);return;}
        if(!error.isEmpty()){unavailable(error);return;}
        if(!stagedCurrent()){stop(true);return;}
        const C::LocalSourcePermit source{aid,digest,consent.value("configurationFingerprint").toString(),
            work->profile,work->kind,bytes,work->clock,isAudio?0:C::maxLocalCues,[live,stagedCurrent]{return live()&&stagedCurrent();}};
        try{
            work->lease=C::reserveLocal(db,queue,owner,generation,source);
            if(!work->lease){stop(false);return;}
        }catch(...){stop(false);return;}
        const auto commit=[=]{
            if(cancelled()||!activeJobs.contains(id)||epochs.value(id)!=epoch)return;
            if(!live()||!stagedCurrent()||(scoped&&!selectedRecognitionPhysicalCurrent())){stop(true);return;}
            try{
                db.transaction([&]{
                    if(!C::localLeaseCurrent(db,work->lease,owner,work->lease.generation,source))throw StoreError("local lease changed");
                    if(isAudio){
                        const auto output=work->output,clock=output.value("clock").toObject();
                        if(work->kind=="audio_wav48"){
                            if(!work->pins48||!Source48QueueProof::resultValid(output,work->clock48,
                                work->pins48->manifestSha,work->runtime48,work->nativeWindows48,work->profile)||
                                output.value("localReceipt48").toObject().value("dependencyInventoryFingerprint")!=work->pins48->inventory||
                                output.value("localReceipt48").toObject().value("conversion").toObject().value("ffmpegSha256")!=work->pins48->ffmpegSha||
                                !stagedCurrent())throw StoreError("48k dual-clock proof unavailable");
                            const auto binding=C::item(C::state(db,queue),aid).value("localBinding").toObject();
                            const QJsonObject record{{"version",1},{"binding",binding},
                                {"profile",Source48QueueProof::profile(work->clock48,work->pins48->manifestSha,work->runtime48)},
                                {"canonical48",output}};
                            const auto receiptId=C::hash(record);const QString space=QString::fromLatin1(Source48QueueProof::space);
                            const auto old=db.get(space,receiptId);
                            if(!old.isEmpty()&&old!=record)throw StoreError("immutable 48k audio receipt conflict");
                            if(old.isEmpty())db.put(space,receiptId,record);
                            if(!C::commitLocalInTransaction(db,work->lease,owner,work->lease.generation,source,[&](const QJsonObject&expected)->std::optional<C::LocalVerifiedReceipt>{
                                if(expected!=binding||db.get(space,receiptId)!=record)return {};
                                // Native interval is measured, ASR/phase/loader completeness
                                // are not. Never promote this pilot as complete.
                                return C::LocalVerifiedReceipt{binding,C::LocalDisposition::Partial,receiptId,work->clock,0,0};
                            }))throw StoreError("48k audio commit failed");
                        }else{
                            if(output.value("status")!="observed"||clock.value("digest")!=digest||
                                clock.value("sourceDurationMs").toInteger()!=work->clock||C::hash(clock)!=work->profile||output.value("windows").toArray().isEmpty())
                                throw StoreError("canonical audio evidence unavailable");
                            const auto binding=C::item(C::state(db,queue),aid).value("localBinding").toObject();
                            const QJsonObject record{{"binding",binding},{"canonical",output}};
                            const auto receiptId=C::hash(record);const QString space="sourceUnderstandingCanonicalAudio/v1/receipts";
                            const auto old=db.get(space,receiptId);
                            if(!old.isEmpty()&&old!=record)throw StoreError("immutable audio receipt conflict");
                            if(old.isEmpty())db.put(space,receiptId,record);
                            if(!C::commitLocalInTransaction(db,work->lease,owner,work->lease.generation,source,[&](const QJsonObject& expected)->std::optional<C::LocalVerifiedReceipt>{
                                if(expected!=binding||db.get(space,receiptId)!=record)return {};
                                return C::LocalVerifiedReceipt{binding,output.value("localAnalysisComplete")==true?C::LocalDisposition::Complete:C::LocalDisposition::Partial,
                                    receiptId,work->clock,0,0};
                            }))throw StoreError("local audio commit failed");
                        }
                    }else{
                        const auto permit=textPermit([live,stagedCurrent]{return live()&&stagedCurrent();});
                        const auto grant=T::grant(permit);const auto grantId=C::hash(grant);
                        const auto old=db.get(T::grantSpace,grantId);
                        if(!old.isEmpty()&&old!=grant)throw StoreError("immutable text grant conflict");
                        if(old.isEmpty())db.put(T::grantSpace,grantId,grant);
                        const auto result=T::commitPreparedInsideTransaction(db,permit,*work->text,[&](const QString&receiptId){
                            const auto record=db.get(T::receiptSpace,receiptId);
                            const bool ok=C::commitLocalInTransaction(db,work->lease,owner,work->lease.generation,source,[&](const QJsonObject&binding)->std::optional<C::LocalVerifiedReceipt>{
                                if(record.isEmpty()||C::hash(record)!=receiptId||record.value("recognitionGrant")!=grant)return {};
                                return C::LocalVerifiedReceipt{binding,C::LocalDisposition::Complete,receiptId,work->textUnion,
                                    work->textCues,work->clock};
                            });
                            return ok?T::Status::Ok:T::Status::Stale;
                        });
                        if(result.status!=T::Status::Ok)throw StoreError("local text commit failed");
                    }
                });
                next();
            }catch(...){
                if(!live()||!stagedCurrent()){stop(true);return;}
                try{if(C::interruptLocalLease(db,work->lease,"verification_failed")){next();return;}}catch(...){}
                stop(false);
            }
        };
        if(!isAudio){commit();return;}
        auto *recognize=new QFutureWatcher<bool>(this);
        connect(recognize,&QFutureWatcherBase::finished,this,[=]{
            const bool exact=recognize->result();recognize->deleteLater();
            if(cancelled()||!activeJobs.contains(id)||epochs.value(id)!=epoch)return;
            if(!exact){stop(true);return;}
            commit();
        });
        recognize->setFuture(QtConcurrent::run([=]{
            AudioTiming::CanonicalSourceOptions options;
            options.digest=digest;options.ffprobe=work->probe;options.ffprobeSha256=work->probeDigest;
            options.editorNominalMs=row.value("durationMs").toInteger();options.streamIndex=0;
            options.current=stagedCurrent;options.cancelled=cancelled;
            const QJsonArray ranges{QJsonObject{{"startMs",0},{"endMs",work->clock}}};
            if(work->kind=="audio_wav48"){
                if(!work->pins48||!work->pins48->verified(stagedCurrent))return false;
                AudioTiming::CanonicalSource48Options dual;
                static_cast<AudioTiming::CanonicalSourceOptions&>(dual)=options;
                dual.ffmpeg=work->pins48->ffmpeg;dual.ffmpegSha256=work->pins48->ffmpegSha;
                dual.ffmpegDependencySha256=work->pins48->dependencies;dual.dependencyInventoryFingerprint=work->pins48->inventory;
                work->output=AudioTiming::canonicalSourceEvidence48(work->audio.staged,ranges,dual);
                if(!work->pins48->verified(stagedCurrent))return false;
            }else work->output=AudioTiming::canonicalSourceEvidence(work->audio.staged,ranges,options);
            return stagedCurrent()&&SourceAudioCache::fileDigest(path,cancelled)==digest&&
                SourceAudioCache::fileDigest(work->audio.staged,cancelled)==digest&&stagedCurrent();
        }));
    });
    prepare->setFuture(QtConcurrent::run([=]()->QString{
        if(!physical())return "source_unavailable";
        const bool can48=C::localApproved(consent,"audio_wav48");
        const qint64 maxAudio=can48?qMax(SourceNativePcmClock::maxFile,SourceNativePcmClock48::maxFile):SourceNativePcmClock::maxFile;
        if(bytes<=0||bytes>(isAudio?maxAudio:C::maxLocalSrtBytes))return "unsupported_stream";
        if(SourceAudioCache::fileDigest(path,cancelled)!=digest)return "source_unavailable";
        if(isAudio){
            if(bytes>maxAudio||bytes<44)return "unsupported_stream";
            if(!copyUnderstandingSource(work->audio,path,sig,stamp,cancelled)||work->audio.digest!=digest)return "source_unavailable";
            work->probeStamp=SourceAudioCache::strongFileStamp(work->probe);
            work->probeDigest=SourceAudioCache::fileDigest(work->probe,cancelled);
            if(work->probeStamp.isEmpty()||work->probeDigest.isEmpty())return "source_unavailable";
            const auto clock=SourceNativePcmClock::observe(work->audio.staged,digest,stagedCurrent);
            if(!clock){
                if(!can48)return "unsupported_stream";
                const auto native=SourceNativePcmClock48::observe(work->audio.staged,digest,stagedCurrent);
                if(!native)return "unsupported_stream";
                auto pins=Source48QueueProof::load(consent.value("audio48RuntimeFingerprint").toString(),stagedCurrent);
                if(!pins||pins->probe!=work->probe||pins->probeSha!=work->probeDigest)return "unsupported_stream";
                work->pins48.emplace(std::move(*pins));
                work->clock=native->durationMs();work->kind="audio_wav48";
                SourceProfileProbe::Options exactProbe;
                exactProbe.ffprobe=work->probe;exactProbe.ffprobeSha256=work->probeDigest;exactProbe.sourceSha256=digest;
                exactProbe.current=stagedCurrent;exactProbe.cancelled=cancelled;
                const auto raw=SourceProfileProbe::inspect(work->audio.staged,exactProbe,
                    {SourceProfileProbe::SelectionMode::NoStream,-1},{SourceProfileProbe::SelectionMode::AbsoluteIndex,0});
                work->clock48=native->corroborate(raw,row.value("durationMs").toInteger());
                if(work->clock48.isEmpty())return "unsupported_stream";
                work->runtime48Stamp=AudioTiming::canonicalSource48RuntimeStamp(work->pins48->ffmpeg);
                work->runtime48=AudioTiming::canonicalSource48RuntimeIdentity(work->pins48->ffmpeg,cancelled);
                if(work->runtime48.isEmpty()||work->runtime48.value("files").toObject().value("decoder")!=work->pins48->ffmpegSha||
                    !work->pins48->verified(stagedCurrent))return "unsupported_stream";
                for(qint64 at=0;at<work->clock;){
                    const auto end=qMin(work->clock,at+60000);
                    const auto pcm=native->window(at,end,stagedCurrent);
                    if(pcm.size()!=(end-at)*96)return "source_unavailable";
                    work->nativeWindows48.append(QJsonObject{{"startMs",at},{"endMs",end},{"sha",SourceAudioCache::hash(pcm)}});at=end;
                }
                work->profile=C::hash(Source48QueueProof::profile(work->clock48,work->pins48->manifestSha,work->runtime48));
                return {};
            }
            work->clock=clock->durationMs();
            SourceProfileProbe::Options probe;
            probe.ffprobe=work->probe;probe.ffprobeSha256=work->probeDigest;probe.sourceSha256=digest;
            probe.current=stagedCurrent;probe.cancelled=cancelled;
            const auto raw=SourceProfileProbe::inspect(work->audio.staged,probe,
                {SourceProfileProbe::SelectionMode::NoStream,-1},{SourceProfileProbe::SelectionMode::AbsoluteIndex,0});
            const auto proven=clock->corroborate(raw,row.value("durationMs").toInteger());
            if(proven.isEmpty())return "unsupported_stream";
            work->profile=C::hash(proven);
        }else{
            if(bytes>C::maxLocalSrtBytes)return "unsupported_stream";
            auto prepared=T::prepareFrozenRecognition(row,textPermit(physical));
            if(!prepared.prepared)return prepared.status==T::Status::DigestMismatch?"source_unavailable":"unsupported_stream";
            work->text.emplace(std::move(*prepared.prepared));work->clock=work->text->clockEnd();
            work->textUnion=work->text->unionMs();work->textCues=work->text->cueCount();
            if(work->clock<=0||work->clock>C::maxQueueMs)return "unsupported_duration";
            work->profile=C::hash({{"kind","authored_srt_v1"},{"schema",T::Receipt::schema()}});
        }
        return {};
    }));
}

// Source-clock pilot revocation is process-local and synchronous, just
// like existing native recognition-route observers. No persisted credential,
// generation recovery, or later A→B→A equality can recreate the admission.
void Studio::admitSourceClock16(const QString&project,const QString&owner){
    if(sourceClock16Lease.generation)retireSourceClock16Owner(sourceClock16Lease.owner,true);
    if(shuttingDown||sourceClock16Generation==std::numeric_limits<quint64>::max())return;
    const auto row=db.get("chat/"+project,owner),basis=row.value("manualSourceUnderstanding").toObject();
    if(row.value("id")!=owner||row.value("role")!="user"||row.value("status")!="pending"||
       basis.value("owner")!=owner||basis.value("projectId")!=project||
       !basis.contains("sourceClock16RuntimeFingerprint"))return;
    SourceClock16NativeLease lease;
    lease.owner=owner;lease.project=project;lease.asset=basis.value("assetId").toString();
    lease.connection=row.value("connectionId").toString();lease.selected=row.value("requestedModel").toString();
    lease.basis=basis;lease.ownerRow=row;lease.ownerRow.remove("status");
    try{lease.config=connectionConfig(lease.connection);}catch(const std::exception&){return;}
    if(lease.config.isEmpty())return;
    lease.generation=++sourceClock16Generation;
    sourceClock16Lease=std::move(lease);
    if(!sourceClock16OwnerCurrent(owner))retireSourceClock16Owner(owner,true);
}
bool Studio::sourceClock16OwnerCurrent(const QString&owner)const{
    const auto &a=sourceClock16Lease;
    if(shuttingDown||!a.generation||a.generation!=sourceClock16Generation||
       a.generation==std::numeric_limits<quint64>::max()||a.owner!=owner||a.config.isEmpty()||
       current.value("id")!=a.project)return false;
    try{
        if(activeConnectionId()!=a.connection||chatModel(a.connection,false,a.project)!=a.selected||
           SourceClock16::configured()!=a.basis.value("sourceClock16RuntimeFingerprint").toString())return false;
        if(understandingRoute(db.get("connections",a.connection),a.selected)!=a.basis.value("route").toObject()||
           connectionConfig(a.connection)!=a.config)return false;
        auto persisted=db.get("chat/"+a.project,a.owner);
        const auto status=persisted.take("status").toString();
        if(!QStringList{"pending","queued","running"}.contains(status)||persisted!=a.ownerRow)return false;
        // Native edits/undo advance durable document revision; compare exact
        // actual source row and physical stamp too, not transient previews.
        auto &store=const_cast<Store&>(db);
        const auto doc=C::actualDocument(store,a.project,a.basis.value("revision").toInteger(-1));
        const auto asset=C::assetRow(doc,a.asset);const auto path=asset.value("path").toString();
        if(asset.isEmpty()||C::hash(asset)!=a.basis.value("assetHash")||
           SourceAudioCache::strongFileStamp(path)!=a.basis.value("stamp").toString()||
           analysisFileSignature(path)!=a.basis.value("signature").toString())return false;
        if(!a.job.isEmpty()){
            const auto job=db.get("jobs",a.job);
            if(epochs.value(a.job)!=a.epoch||job.value("id")!=a.job||job.value("status")!="running"||
               job.value("stage")!="analyze"||job.value("projectId")!=a.project||job.value("scope")!=a.project||
               job.value("messageId")!=a.owner||job.value("manualSourceUnderstanding")!=a.basis||
               job.value("analysisRequest")!=QJsonObject{{"assetId",a.asset},{"refresh",true}}||
               !ProjectRoute::jobValid(db,job))return false;
        }
        return true;
    }catch(const std::exception&){return false;}
}
bool Studio::bindSourceClock16Job(const QString&owner,const QString&job,quint64 epoch,const std::shared_ptr<std::atomic_bool>&token){
    if(!sourceClock16OwnerCurrent(owner)||!sourceClock16Lease.job.isEmpty()||!token||token->load())return false;
    sourceClock16Lease.job=job;sourceClock16Lease.epoch=epoch;sourceClock16Lease.token=token;
    if(!sourceClock16OwnerCurrent(owner)){retireSourceClock16Owner(owner);return false;}
    return true;
}
bool Studio::armSourceClock16Terminal(const QString&job,const QString&receipt,const QJsonObject&completion){
    auto &a=sourceClock16Lease;
    if(a.job!=job||!a.token||a.token->load()||!activeJobs.contains(job)||
       sourceAudioCancels.value(job)!=a.token||!sourceClock16OwnerCurrent(a.owner)||
       !a.armedReceipt.isEmpty()||!C::fingerprint(receipt)||completion.isEmpty())return false;
    a.armedReceipt=receipt;a.completionHash=C::hash(completion);
    return true;
}
bool Studio::sourceClock16TerminalAllowed(const QJsonObject&job){
    // Called inside updateJob's existing terminal SQLite transaction.
    // Normal finishJob retires its worker token before this commit. Do not
    // mistake that normal release for mutation revocation: the separately
    // armed one-use lease must still be present and exact here.
    const auto &a=sourceClock16Lease;
    const auto completion=job.value("sourceUnderstanding").toObject();
    if(!a.generation||a.job!=job.value("id")||a.owner!=job.value("messageId")||
       a.project!=job.value("projectId")||a.basis!=job.value("manualSourceUnderstanding").toObject()||
       a.armedReceipt.isEmpty()||a.armedReceipt!=job.value(SourceClock16Store::linkKey)||
       a.completionHash!=C::hash(completion)||!sourceClock16OwnerCurrent(a.owner))return false;
    const auto doc=C::actualDocument(db,a.project,a.basis.value("revision").toInteger(-1));
    const auto row=C::assetRow(doc,a.asset);
    const SourceClock16Store::Permit permit{a.project,a.owner,a.asset,a.job,a.basis.value("revision").toInteger(-1),
        row,a.basis,[this,owner=a.owner]{return sourceClock16OwnerCurrent(owner);}};
    if(SourceClock16Store::validJob(db,permit,true).isEmpty())return false;
    const auto record=db.get(SourceClock16Store::receiptSpace,a.armedReceipt),ev=record.value("evidence").toObject();
    return C::hash(record)==a.armedReceipt&&record.value("state")=="provisional_until_exact_native_completion"&&
        record.value("binding")==SourceClock16Store::binding(permit)&&record.value("completionHash")==a.completionHash&&
        SourceClock16Store::completionValid(db,permit,completion,ev)&&sourceClock16OwnerCurrent(a.owner);
}
void Studio::retireSourceClock16Owner(const QString&owner,bool notify){
    if(!sourceClock16Lease.generation||sourceClock16Lease.owner!=owner)return;
    const auto job=sourceClock16Lease.job,project=sourceClock16Lease.project;
    const auto epoch=sourceClock16Lease.epoch;
    // Atomically cancel worker and irreversibly invalidate before returning
    // from the native mutation. Delayed UI feedback is not a safety gate.
    if(sourceClock16Lease.token)sourceClock16Lease.token->store(true);
    sourceClock16Lease={};
    if(sourceClock16Generation<std::numeric_limits<quint64>::max())++sourceClock16Generation;
    if(!notify||shuttingDown)return;
    QTimer::singleShot(0,this,[this,job,project,owner,epoch]{
        if(shuttingDown)return;
        if(!job.isEmpty()&&activeJobs.contains(job)&&epochs.value(job)==epoch){
            failJob(job,"素材识别范围已变化。");return;
        }
        const auto state=db.get("chat/"+project,owner).value("status").toString();
        if(QStringList{"pending","queued","running"}.contains(state)){
            setMessageStatus(project,owner,"stopped");emit conversationChanged();emit jobsChanged();dispatchNext(project);
        }
    });
}
void Studio::observeSourceClock16Authority(){
    // Direct native settings/project/catalog/owner mutations already expose
    // each intermediate state, including rapid A→B→A on one event turn.
    if(sourceClock16Lease.generation&&!sourceClock16OwnerCurrent(sourceClock16Lease.owner)){
        const auto owner=sourceClock16Lease.owner;retireSourceClock16Owner(owner,true);
    }
}

void Studio::beginManualSourceUnderstanding(QJsonObject j) {
    const auto id=j.value("id").toString(),pid=j.value("projectId").toString();
    const auto doc=db.get("documents",pid);
    // Separate, explicit one-asset recognition transaction. Never fall
    // into general planner/legacy analysis after this route is selected.
    const auto queue=j.value("sourceUnderstandingQueue").toString();
    const bool queued=!queue.isEmpty();
    const bool scoped=C::selectedJobReserved(db,id,j);
    if(scoped&&(!queued||j.value("analysisAssetId").toString().isEmpty()||
       !selectedRecognitionCurrent(j.value("messageId").toString(),queue,id,j.value("analysisAssetId").toString()))){
        stopSelectedRecognition(j.value("messageId").toString(),id);return;
    }
    const auto selectedAsset=queued?C::assetRow(doc,j.value("analysisAssetId").toString()):QJsonObject{};
    const auto proof=queued?QJsonObject{{"version",1},{"projectId",pid},{"owner",j.value("messageId")},{"assetId",selectedAsset.value("id")},
        {"assetHash",C::hash(selectedAsset)},{"revision",doc.value("revision")},
        {"signature",analysisFileSignature(selectedAsset.value("path").toString())},
        {"stamp",SourceAudioCache::strongFileStamp(selectedAsset.value("path").toString())},
        {"route",understandingRoute(db.get("connections",j.value("connectionId").toString()),j.value("requestedModel").toString())}}:
        j.value("manualSourceUnderstanding").toObject();
    const auto aid=proof.value("assetId").toString(),mid=j.value("messageId").toString();
    const auto cid=j.value("connectionId").toString(),selected=j.value("requestedModel").toString();
    const auto route=proof.value("route").toObject();
    const auto assets=doc.value("assets").toArray();
    const auto idx=indexOfId(assets,aid);
    const auto asset=idx<0?QJsonObject{}:assets.at(idx).toObject();
    const auto path=asset.value("path").toString(),signature=proof.value("signature").toString(),
        stamp=proof.value("stamp").toString();
    const auto duration=asset.value("durationMs").toInteger(-1);
    const QJsonArray ranges{QJsonObject{{"startMs",0},{"endMs",duration}}};
    const auto epoch=epochs.value(id);
    const auto uiVersion=queued?db.get("chat/"+pid,mid).value("sourceRecognitionUiVersion"):QJsonValue(QJsonValue::Undefined);
    const auto uiSources=uiVersion==1?SourceRecognitionView::frozenSources(db,pid,mid):QJsonObject{};
    const bool pairedChild=queued&&id==normalRoleChildJob&&!normalRoleChildJob.isEmpty();
    const auto uiCurrent=[this,pid,mid,id,queue,aid,queued,uiVersion,uiSources,pairedChild,scoped]{
        if(scoped&&!selectedRecognitionCurrent(mid,queue,id,aid))return false;
        if(pairedChild&&(id!=normalRoleChildJob||!normalRoleChildCurrent(mid,queue)))return false;
        if(!queued)return true;
        const auto owner=db.get("chat/"+pid,mid);
        return owner.value("sourceRecognitionUiVersion")==uiVersion&&
            (uiVersion!=1||(!uiSources.isEmpty()&&SourceRecognitionView::frozenSources(db,pid,mid)==uiSources));
    };
    auto ownerCurrent=[this,id,pid,aid,mid,cid,selected,route,proof,asset,path,signature,stamp,epoch,queued,queue,uiCurrent,scoped]{
        const auto liveJob=db.get("jobs",id),actual=db.get("documents",pid),owner=db.get("chat/"+pid,mid);
        const auto rows=actual.value("assets").toArray();
        int matching=0,ids=0;
        for(const auto &v:rows)if(v.toObject().value("id")==aid){++ids;if(v.toObject()==asset)++matching;}
        return uiCurrent()&&((scoped&&selectedRecognition.context.ordinary)||sourceUnderstandingEnabled())&&!shuttingDown&&activeJobs.contains(id)&&epochs.value(id)==epoch&&
            current.value("id")==pid&&actual.value("id")==pid&&actual.value("revision")==proof.value("revision")&&
            db.get("projects",pid).value("trashedAt").toString().isEmpty()&&
            liveJob.value("status")=="running"&&liveJob.value("stage")=="analyze"&&liveJob.value("scope")==pid&&
            liveJob.value("projectId")==pid&&liveJob.value("messageId")==mid&&
            (queued?(liveJob.value("sourceUnderstandingQueue")==queue&&owner.value("sourceUnderstandingQueue")==queue&&
                C::state(db,queue).value("activeOwner")==mid&&C::state(db,queue).value("runAllowed")==true&&
                C::manifestCurrent(db,C::manifest(db,queue),{pid,mid,proof.value("revision").toInteger(-1),
                    owner.value("sourceUnderstandingConsent").toObject(),[]{return true;}})):
                liveJob.value("manualSourceUnderstanding")==proof)&&
            liveJob.value("analysisOnly")==true&&liveJob.value("adviceOnly")==true&&
            liveJob.value("analysisRequest").toObject()==(scoped?C::selectedRequest(owner.value("sourceUnderstandingConsent").toObject()):
                queued?QJsonObject{{"allImported",true}}:QJsonObject{{"assetId",aid},{"refresh",true}})&&
            !liveJob.value("wantsExport").toBool()&&!liveJob.value("requiresTimelineEdit").toBool()&&
            !liveJob.value("manager").toBool()&&!liveJob.value("batch").toBool()&&liveJob.value("commands").toArray().isEmpty()&&
            liveJob.value("sourcePaths").toArray().isEmpty()&&liveJob.value("attachments").toArray().isEmpty()&&
            owner.value("id")==mid&&owner.value("role")=="user"&&owner.value("status")=="running"&&
            owner.value("analysisOnly")==true&&(queued||owner.value("manualSourceUnderstanding")==proof)&&
            (!proof.contains("sourceClock16RuntimeFingerprint")||sourceClock16OwnerCurrent(mid))&&
            owner.value("analysisRequest")==liveJob.value("analysisRequest")&&owner.value("connectionId")==cid&&
            owner.value("requestedModel")==selected&&owner.value("text")==liveJob.value("prompt")&&
            ProjectRoute::jobValid(db,liveJob)&&matching==1&&ids==1&&
            activeConnectionId()==cid&&chatModel(cid,false,pid)==selected&&
            !signature.isEmpty()&&!stamp.isEmpty()&&analysisFileSignature(path)==signature&&
            SourceAudioCache::strongFileStamp(path)==stamp&&
            !route.isEmpty()&&liveJob.value("connectionId")==cid&&liveJob.value("requestedModel")==selected&&
            understandingRoute(db.get("connections",cid),selected)==route;
    };
    const auto queueOwnerCurrent=[this,id,pid,mid,cid,selected,route,epoch,queue,uiCurrent,scoped]{
        const auto live=db.get("jobs",id),o=db.get("chat/"+pid,mid);
        return uiCurrent()&&!shuttingDown&&((scoped&&selectedRecognition.context.ordinary)||sourceUnderstandingEnabled())&&activeJobs.contains(id)&&epochs.value(id)==epoch&&
            current.value("id")==pid&&activeConnectionId()==cid&&chatModel(cid,false,pid)==selected&&
            understandingRoute(db.get("connections",cid),selected)==route&&live.value("status")=="running"&&
            live.value("sourceUnderstandingQueue")==queue&&o.value("status")=="running"&&o.value("sourceUnderstandingQueue")==queue;
    };
    const auto qOwner=C::OwnerPermit{pid,mid,doc.value("revision").toInteger(-1),
        db.get("chat/"+pid,mid).value("sourceUnderstandingConsent").toObject(),queueOwnerCurrent};
    const auto nextAsset=[this,id]{releaseSourceAnalysis(id);queueAdvance(id);};
    if(queued&&duration>0&&duration<=600000){
        if(uiVersion==1){
            const auto frozen=uiSources.value(aid).toObject();
            // Consent freezes the actual file metadata before this queue
            // runs, including later assets. Existing staged full SHA checks
            // remain mandatory. A replacement never borrows prior consent.
            if(frozen.size()!=2||frozen.value("signature")!=signature||frozen.value("stamp")!=stamp){
                if(scoped){stopSelectedRecognition(mid,id);return;}
                auto live=db.get("jobs",id);live["sourceRecognitionOwnerStale"]=true;updateJob(live);
                pauseSourceUnderstandingQueue(live,false);failJob(id,"原片已变化，请重新授权。");return;
            }
        }
    }
    if(queued&&(duration<=0||duration>600000||signature.isEmpty()||stamp.isEmpty()||QFileInfo(path).size()>C::maxSourceBytes)){
        if(C::unsupported(db,queue,qOwner,C::state(db,queue).value("generation").toInteger(-1),aid,
                duration<=0||duration>600000?"unsupported_duration":"source_unavailable"))nextAsset();
        else {pauseSourceUnderstandingQueue(j,false);failJob(id,"识别范围待核对。");}
        return;
    }
    if(proof.value("version")!=1||proof.value("projectId")!=pid||proof.value("owner")!=mid||
       aid.isEmpty()||idx<0||
       asset.value("kind")!="video"||!Edit::isImportedAsset(asset)||proof.value("assetHash")!=SourceUnderstanding::hash(asset)||
       duration<=0||duration>600000||!ownerCurrent()){
        failJob(id,"素材或识别范围已变化，请重新识别。");return;
    }
    if(sourceAudioCancels.contains(id))return;
    if(!queued&&j.value("manualUnderstandingAttempted").toBool()){
        failJob(id,"识别已中断，请重新发起。");return;
    }
    const auto work=std::make_shared<ManualUnderstandingWork>();
    const auto token=std::make_shared<std::atomic_bool>(false);
    const auto cancelled=[token,shutdown=appShutdown]{return token->load()||shutdown->load();};
    if(!queued&&proof.contains("sourceClock16RuntimeFingerprint")&&!bindSourceClock16Job(mid,id,epoch,token)){
        failJob(id,"素材识别授权已变化，请重新发起。");return;
    }
    sourceAudioCancels.insert(id,token);
    const auto currentPermit=[this,id,token,ownerCurrent,cancelled]{
        return !cancelled()&&sourceAudioCancels.value(id)==token&&ownerCurrent();
    };
    const auto worker=QFileInfo(helperPath()).canonicalFilePath();
    const auto ffprobe=QFileInfo(AudioTiming::executable("ffprobe")).canonicalFilePath();
    work->helper=worker;work->probe=ffprobe;work->visualDecoder=understandingVisualDecoder(worker);
    // A bounded adaptive observation, not every possible frame transfer.
    const auto sampling=analysisSampling(ranges,qMax(asset.value("width").toInt(),asset.value("height").toInt()),
        QThread::idealThreadCount(),understandingPhysicalMemoryBytes(),false,false,false);
    if(!queued)j["manualUnderstandingAttempted"]=true;j["phase"]="核对素材与原声";j["analysisAssetId"]=aid;
    j["progress"]=.08;updateJob(j);
    if(!currentPermit()){
        if(activeJobs.contains(id)&&epochs.value(id)==epoch)failJob(id,"素材识别范围已变化。");
        return;
    }
    const auto fileCurrent=[work,path,signature,stamp,cancelled]{
        return !cancelled()&&analysisFileSignature(path)==signature&&SourceAudioCache::strongFileStamp(path)==stamp&&
            !work->stagedStamp.isEmpty()&&analysisFileSignature(work->staged)==work->stagedSignature&&
            SourceAudioCache::strongFileStamp(work->staged)==work->stagedStamp&&
            !work->helperStamp.isEmpty()&&SourceAudioCache::strongFileStamp(work->helper)==work->helperStamp&&
            !work->probeStamp.isEmpty()&&SourceAudioCache::strongFileStamp(work->probe)==work->probeStamp&&
            understandingVisualDecoder(work->helper)==work->visualDecoder&&
            (work->visualDecoder.isEmpty()||(!work->visualDecoderStamp.isEmpty()&&
                SourceAudioCache::strongFileStamp(work->visualDecoder)==work->visualDecoderStamp));
    };
    const auto sourcePermit=[work,aid,qOwner,path,currentPermit,fileCurrent]{
        return C::SourcePermit{aid,work->digest,qOwner.consent.value("configurationFingerprint").toString(),
            work->profile,QFileInfo(path).size(),[currentPermit,fileCurrent]{return currentPermit()&&fileCurrent();}};
    };
    const auto failure=[this,queued,scoped,id,mid,queue,aid,qOwner,work,sourcePermit,nextAsset](QString reason){
        if(!queued){failJob(id,reason);return;}
        try{
            if(work->lease&&C::fail(db,work->lease,qOwner,C::state(db,queue).value("generation").toInteger(-1),sourcePermit(),"provider_failed")){
                nextAsset();return;
            }
            if(!work->lease&&C::unsupported(db,queue,qOwner,C::state(db,queue).value("generation").toInteger(-1),aid,
                    reason==QStringLiteral("当前素材音视频轨或时间基待核对。")?"unsupported_stream":
                    "source_unavailable")){
                nextAsset();return;
            }
        }catch(...){}
        if(scoped){stopSelectedRecognition(mid,id);return;}
        auto live=db.get("jobs",id);
        live["sourceRecognitionSummary"]=queueSummary(C::state(db,queue),
            reason==QStringLiteral("素材识别预算不足，已暂停。"));
        updateJob(live);pauseSourceUnderstandingQueue(live,false);failJob(id,reason);
    };
    auto *prepare=new QFutureWatcher<QString>(this);
    connect(prepare,&QFutureWatcherBase::finished,this,
        [this,id,pid,mid,aid,cid,selected,route,asset,path,signature,stamp,epoch,work,token,
         currentPermit,fileCurrent,cancelled,sampling,ranges,duration,prepare,queued,queue,qOwner,sourcePermit,failure,nextAsset,proof,pairedChild,scoped]{
        prepare->deleteLater();
        const auto error=prepare->result();
        if(cancelled()||epochs.value(id)!=epoch||!activeJobs.contains(id))return;
        if(!error.isEmpty()||!currentPermit()||!fileCurrent()||QFileInfo(helperPath()).canonicalFilePath()!=work->helper){
            failure(error.isEmpty()?QStringLiteral("素材识别范围已变化。"):error);return;
        }
        try{
        if(queued){
            work->plan=QJsonObject{{"startMs",0},{"endMs",duration},{"sampling",sampling},{"audioRequested",work->hasAudio}};
            const auto src=sourcePermit();const auto item=C::item(C::state(db,queue),aid);
            const auto gen=[&]{return C::state(db,queue).value("generation").toInteger(-1);};
            if(item.value("state")=="queued"&&!C::bindAsset(db,queue,qOwner,gen(),src,QJsonArray{work->plan})){
                failure("素材识别预算或范围待核对。");return;}
            if(C::item(C::state(db,queue),aid).value("state")=="complete"){nextAsset();return;}
            const auto currentQueue=C::state(db,queue);
            if(currentQueue.value("usedRemotePosts").toInteger()+C::remoteReservation(work->plan)>
                    qOwner.consent.value("budget").toObject().value("remotePosts").toInteger()){
                failure("素材识别预算不足，已暂停。");return;
            }
            work->lease=C::reserve(db,queue,qOwner,gen(),src,0);
            if(!work->lease||(work->hasAudio&&!C::beginPhase(db,work->lease,qOwner,gen(),src,
                    work->unavailableSpeechPhase.isEmpty()?QStringLiteral("speech"):work->unavailableSpeechPhase))){
                failure("素材识别预算或范围待核对。");return;}
        }
        QJsonObject connection;
        if(scoped)connection=selectedRecognition.context.connection;
        else {
            try{connection=connectionConfig(cid);}
            catch(const std::exception&){failure("视觉模型连接不可用。");return;}
            connection["model"]=selected;connection["vision"]=true;connection["visionModel"]=route.value("visionModel");
            connection["sessionId"]=id;
        }
        auto liveJob=db.get("jobs",id);liveJob["phase"]="识别原片抽帧";liveJob["progress"]=.42;updateJob(liveJob);
        if(!currentPermit()||!fileCurrent()||QFileInfo(helperPath()).canonicalFilePath()!=work->helper){
            if(activeJobs.contains(id)&&epochs.value(id)==epoch)failure("素材识别范围已变化。");return;
        }
        // Pass neither actual ASR text nor project/asset name to independent
        // visual model. The helper sees the staged private source only.
        QJsonObject request{{"op","analyze"},{"multimodalEvidenceVersion",1},{"path",work->staged},
            {"assetKind","video"},{"sourceRanges",ranges},{"durationMs",duration},{"sourceStudy",false},
            {"sampling",sampling},{"sourceKey",SourceUnderstanding::hash({{"source",work->digest},{"profile",work->profile}})},
            {"cacheDir",work->scratch.filePath("visual-cache")},{"connection",connection}};
        if(queued&&(!C::beginPhase(db,work->lease,qOwner,C::state(db,queue).value("generation").toInteger(-1),sourcePermit(),"visual")||
                    !C::leaseCurrent(db,work->lease,qOwner,sourcePermit()))){
            failure("素材识别范围待核对。");return;
        }
        const auto generation=(scoped||pairedChild)?C::state(db,queue).value("generation").toInteger(-1):-1;
        std::function<bool()> phase;
        if(pairedChild)phase=[this,id,queue,work,qOwner,sourcePermit,currentPermit,fileCurrent,generation]{
            return id==normalRoleChildJob&&generation>=0&&currentPermit()&&fileCurrent()&&
                QFileInfo(helperPath()).canonicalFilePath()==work->helper&&C::state(db,queue).value("generation")==generation&&
                C::leaseCurrent(db,work->lease,qOwner,sourcePermit());};
        std::shared_ptr<SelectedRecognitionPhase> selectedPhase;
        if(scoped){
            if(!selectedRecognitionCurrent(mid,queue,id,aid)||generation<0||selectedRecognition.visualArmed.contains(aid)||
               selectedRecognition.phase||request.value("path")!=work->staged||work->staged.isEmpty()||work->digest!=asset.value("contentId")){
                stopSelectedRecognition(mid,id);return;
            }
            selectedPhase=std::make_shared<SelectedRecognitionPhase>();
            selectedPhase->owner=mid;selectedPhase->queue=queue;selectedPhase->job=id;selectedPhase->asset=aid;
            selectedPhase->epoch=selectedRecognition.epoch;selectedPhase->body=without(request,{"connection"});
            selectedPhase->current=[this,queue,work,qOwner,sourcePermit,currentPermit,fileCurrent,generation]{
                return currentPermit()&&fileCurrent()&&QFileInfo(helperPath()).canonicalFilePath()==work->helper&&
                    C::state(db,queue).value("generation")==generation&&C::leaseCurrent(db,work->lease,qOwner,sourcePermit());
            };
            selectedRecognition.visualArmed.insert(aid);selectedRecognition.phase=selectedPhase;
        }
        launchWorker(id,request,
            [this,id,pid,mid,aid,cid,route,asset,path,signature,stamp,epoch,work,token,currentPermit,fileCurrent,
             cancelled,sampling,ranges,duration,queued,queue,qOwner,sourcePermit,failure,nextAsset,proof,selectedPhase](QJsonObject result,QString err){
            if(cancelled()||epochs.value(id)!=epoch||!activeJobs.contains(id))return;
            if(selectedPhase&&(!selectedPhase->sent||selectedRecognition.phase!=selectedPhase||
               !selectedPhase->current()||!selectedRecognitionPhysicalCurrent())){
                stopSelectedRecognition(mid,id);return;
            }
            if(selectedPhase){
                if(containsRecognitionCredential(result,selectedRecognition.context.connection.value("apiKey").toString())){
                    stopSelectedRecognition(mid,id);return;
                }
                QJsonObject usage;
                for(auto key:{"input","output","cached","remoteRequests","cachedFrames","frames","structuredRetries"}){
                    const auto count=result.value("usage").toObject().value(key);
                    if(C::num(count,0,9007199254740991LL))usage[key]=count;
                }
                if(!usage.isEmpty()){
                    usage["provider"]="api";usage["model"]=route.value("visionModel");
                    logUsage({{"usage",usage}},{{"id",id},{"projectId",pid},{"connectionId",cid},{"model",route.value("visionModel")}},"analysis");
                }
            }else logUsage(result,{{"id",id},{"projectId",pid},{"connectionId",cid},{"model",route.value("visionModel")}},"analysis");
            if((!err.isEmpty()&&(!queued||!work->hasAudio||!work->unavailableSpeechPhase.isEmpty()))||!currentPermit()||!fileCurrent()){
                failure("原片画面观察未完成，请重新识别。");return;
            }
            auto data=err.isEmpty()?result.value("analysis").toObject():QJsonObject{{"segments",QJsonArray{}},{"visualEvidenceVersion",1}};
            if((err.isEmpty()&&!understoodVisualCurrent(data,sampling,route.value("visionModel").toString()))||
               (!data.value("audio").isUndefined()&&!data.value("audio").toObject().isEmpty())||
               (data.contains("durationMs")&&data.value("durationMs")!=duration)){
                failure("原片观察时间或来源待核对。");return;
            }
            data["audio"]=work->audio;data["durationMs"]=duration;
            const auto compact=MultimodalEvidence::build(data,ranges,0);
            if(compact.value("status")!="observations_only"){
                failure("素材观察证据不完整，请重新识别。");return;
            }
            // Final full byte/actual runtime verification happens away
            // from the UI thread, not through stale size/mtime.
            auto *verify=new QFutureWatcher<bool>(this);
            connect(verify,&QFutureWatcherBase::finished,this,
                [this,id,pid,mid,aid,asset,path,signature,epoch,work,token,currentPermit,fileCurrent,cancelled,
                 data,ranges,compact,verify,queued,queue,qOwner,sourcePermit,failure,nextAsset,proof,selectedPhase]{
                verify->deleteLater();
                if(cancelled()||epochs.value(id)!=epoch||!activeJobs.contains(id))return;
                const auto receiptCurrent=[&]{
                    return !work->hasAudio||(queued&&!work->unavailableSpeechPhase.isEmpty()&&work->audioReceipt.isEmpty()&&
                        work->audio==QJsonObject{{"status","unavailable"},{"speech",QJsonArray{}}})||
                        AudioTiming::sourceEvidenceReceiptCurrent(work->audioReceipt,work->audio,
                        work->staged,ranges,work->digest,work->stagedSignature);
                };
                const auto finalCurrent=[&]{return currentPermit()&&fileCurrent()&&receiptCurrent()&&
                    (!selectedPhase||(selectedRecognition.phase==selectedPhase&&selectedPhase->sent&&selectedRecognitionPhysicalCurrent()))&&
                    QFileInfo(helperPath()).canonicalFilePath()==work->helper&&
                    QFileInfo(AudioTiming::executable("ffprobe")).canonicalFilePath()==work->probe;};
                if(!verify->result()||!finalCurrent()){
                    failure("原片内容或识别配置已变化。");return;
                }
                QString ref,chunk;
                QJsonObject point;
                try{
                    // Raw ref is immutable/private. Its isolated path
                    // index is never the generic v2 observation/facts
                    // index, and failures cannot replace legacy evidence.
                    ref=SourceAnalysis::save(db,work->digest,ranges,data,
                        queued?"sourceUnderstanding/v1/queue/"+work->lease.token:"sourceUnderstanding/v1/manual/"+id,signature,false,false);
                    SourceUnderstanding::Grant grant{pid,mid,aid,work->digest,work->profile,ranges,{ref},finalCurrent};
                    chunk=SourceUnderstanding::publish(db,grant,ref,ranges.first().toObject());
                    const auto frames=compact.value("frames").toArray();
                    bool pointOk=queued&&frames.isEmpty();
                    if(!frames.isEmpty()){
                        const auto first=frames.first().toObject().value("sampleMs").toInteger(-1);
                        point=SourceUnderstanding::query(db,grant,{SourceUnderstanding::Mode::Point,first,0,{},0});
                        pointOk=point.value("status")=="observations_only"&&point.value("nearestVisual").toObject().value("sampleMs")==first;
                    }
                    if(chunk.isEmpty()||!pointOk||!finalCurrent())
                        throw StoreError("understanding evidence unavailable");
                }catch(const std::exception&){
                    failure("素材证据未能完整保存，请重新识别。");return;
                }
                if(queued){
                    try{
                    const auto src=sourcePermit();const auto gen=[&]{return C::state(db,queue).value("generation").toInteger(-1);};
                    const auto proofCurrent=[&]{return finalCurrent();};
                    const C::ProducerProof produced{ref,chunk,C::hash(work->plan),C::hash({{"helper",work->helperDigest},{"probe",work->probeDigest}}),
                        work->hasAudio&&work->unavailableSpeechPhase.isEmpty()?C::hash(work->audioReceipt):QString{},work->lease.token,work->digest,C::hash(work->profile),
                        src.configurationFingerprint,proofCurrent};
                    if(!C::beginPhase(db,work->lease,qOwner,gen(),src,"fusion")||
                       !C::commit(db,work->lease,qOwner,gen(),src,produced)){
                        failure("素材证据未能完整保存。");return;}
                    nextAsset();return;
                    }catch(const std::exception&){failure("素材证据未能完整保存。");return;}
                }
                auto saved=db.get("jobs",id);
                saved["analysis"]=QJsonArray{QJsonObject{{"assetId",aid},{"ref",ref},{"contentId",work->digest},
                    {"sourceRanges",ranges},{"signature",signature},{"path",path},{"cached",false},
                    {"activityName",asset.value("name")},{"activityFrames",compact.value("frames").toArray().size()}}};
                // Private per-owner authorization link. A future query
                // still needs a fresh host current source/owner grant.
                saved["sourceUnderstanding"]=QJsonObject{{"version",1},{"profile",work->profile},{"rawRef",ref},
                    {"chunk",chunk},{"assetId",aid},{"digest",work->digest},{"ranges",ranges},
                    {"coverage","sampled_points_only"},{"audioStatus",work->audio.value("status")},
                    {"pointQueryVerified",true}};
                if(proof.contains("sourceClock16RuntimeFingerprint")){
                    // Stage only private immutable proof. No current clock
                    // pointer exists until finishJob's existing transaction
                    // persists this exact private link on the completed job.
                    QString provisional;
                    if(!work->nativeClock16.evidence().isEmpty()){
                        try{
                            const SourceClock16Store::Permit permit{pid,mid,aid,id,proof.value("revision").toInteger(-1),asset,proof,finalCurrent};
                            db.transaction([&]{
                                provisional=SourceClock16Store::stageInside(db,permit,work->nativeClock16,
                                    saved.value("sourceUnderstanding").toObject());
                                if(provisional.isEmpty())throw StoreError("native source-clock scope unavailable");
                            });
                        }catch(const std::exception&){provisional.clear();}
                    }
                    if(!finalCurrent()){failure("原片内容或识别配置已变化。");return;}
                    if(!provisional.isEmpty()&&work->nativeClock16.current(finalCurrent)&&
                       armSourceClock16Terminal(id,provisional,saved.value("sourceUnderstanding").toObject()))
                        saved[SourceClock16Store::linkKey]=provisional;
                    Diagnostics::record("source_clock16.native_receipt",{{"staged",saved.contains(SourceClock16Store::linkKey)},
                        {"reason",saved.contains(SourceClock16Store::linkKey)?"provisional_until_native_terminal":
                            work->nativeClock16.evidence().isEmpty()?"unsupported_or_unavailable":"scope_changed"}},
                        saved.contains(SourceClock16Store::linkKey)?Diagnostics::Level::Info:Diagnostics::Level::Warning);
                }
                const auto audioStatus=work->audio.value("status").toString();
                saved["reply"]=audioStatus=="unavailable"?QStringLiteral("已保存抽帧观察，原声待核对。"):
                    audioStatus=="no_audio_track"?QStringLiteral("已保存抽帧观察，素材无音轨。"):
                        QStringLiteral("已保存抽帧及原声观察，未覆盖内容待核对。");
                finishJob(saved);
            });
            verify->setFuture(QtConcurrent::run([work,path,fileCurrent,cancelled]{
                return fileCurrent()&&SourceAudioCache::fileDigest(path,cancelled)==work->digest&&
                    SourceAudioCache::fileDigest(work->staged,cancelled)==work->digest&&
                    SourceAudioCache::stableRuntimeDigest(work->helper,cancelled)==work->helperDigest&&
                    SourceAudioCache::stableRuntimeDigest(work->probe,cancelled)==work->probeDigest&&
                    (work->visualDecoder.isEmpty()||SourceAudioCache::stableRuntimeDigest(work->visualDecoder,cancelled)==work->visualDecoderDigest)&&
                    (work->nativeClock16.evidence().isEmpty()||work->nativeClock16.verify(fileCurrent))&&fileCurrent();
            }));
        },{},std::move(phase),{},selectedPhase);
        }catch(const std::exception&){failure("素材任务保存待核对。");}
    });
    const auto knownDigest=asset.value("contentId").toString();
    // Capture authorization only on the owning thread. The worker cannot
    // infer permission from settings or published records. Every result is
    // rechecked against this job and the current physical source.
    const bool approvedLocalSpeech=scoped&&selectedRecognition.context.ordinary;
    if(approvedLocalSpeech&&(!queued||qOwner.consent.value("localSpeech")!=true||
       qOwner.consent.value("refresh")!=true||!selectedRecognitionCurrent(mid,queue,id,aid))){
        stopSelectedRecognition(mid,id);return;
    }
    prepare->setFuture(QtConcurrent::run([work,path,signature,stamp,duration,route,sampling,ranges,fileCurrent,cancelled,queued,qOwner,proof,scoped,knownDigest,approvedLocalSpeech]()->QString{
        try{
            if(work->helper.isEmpty()||work->probe.isEmpty()||
               !copyUnderstandingSource(*work,path,signature,stamp,cancelled)||
               (scoped&&(!C::fingerprint(knownDigest)||work->digest!=knownDigest)))
                return "原片不可核对，未发送画面。";
            work->helperStamp=SourceAudioCache::strongFileStamp(work->helper);
            work->probeStamp=SourceAudioCache::strongFileStamp(work->probe);
            work->helperDigest=SourceAudioCache::stableRuntimeDigest(work->helper,cancelled);
            work->probeDigest=SourceAudioCache::stableRuntimeDigest(work->probe,cancelled);
#ifdef Q_OS_WIN
            if(work->visualDecoder.isEmpty())return "画面解码组件待核对。";
            work->visualDecoderStamp=SourceAudioCache::strongFileStamp(work->visualDecoder);
            work->visualDecoderDigest=SourceAudioCache::stableRuntimeDigest(work->visualDecoder,cancelled);
            if(work->visualDecoderDigest.isEmpty())return "画面解码组件待核对。";
#endif
            if(!fileCurrent()||work->helperDigest.isEmpty()||work->probeDigest.isEmpty())return "识别组件待核对。";
            SourceProfileProbe::Options probeOptions;
            probeOptions.ffprobe=work->probe;probeOptions.ffprobeSha256=work->probeDigest;
            probeOptions.sourceSha256=work->digest;probeOptions.current=fileCurrent;probeOptions.cancelled=cancelled;
            auto report=SourceProfileProbe::inspect(work->staged,probeOptions);
            QList<QJsonObject> videos,audios;
            for(auto value:report.value("streams").toArray()){
                const auto stream=value.toObject();
                if(stream.value("type")=="video")videos.append(stream);
                else if(stream.value("type")=="audio")audios.append(stream);
            }
            // Current decoder/ASR do not prove selection amongst multiple
            // streams or nonzero presentation lead-ins; do not guess.
            if(report.value("status")!="metadata_observed"||videos.size()!=1||audios.size()>1||
               videos.first().value("attachedPicture")!=false||
               report.value("formatOriginMicros")!=0||!report.value("formatDurationMicros").isDouble()||
               qAbs(report.value("formatDurationMicros").toInteger()-duration*1000)>1000||
               videos.first().value("startPtsMicrosFloor")!=0||
               (!audios.isEmpty()&&audios.first().value("startPtsMicrosFloor")!=0))
                return "当前素材音视频轨或时间基待核对。";
            using SM=SourceProfileProbe::SelectionMode;
            report=SourceProfileProbe::select(report,{SM::AbsoluteIndex,videos.first().value("index").toInt(-1)},
                audios.isEmpty()?SourceProfileProbe::Selection{SM::NoStream,-1}:
                    SourceProfileProbe::Selection{SM::AbsoluteIndex,audios.first().value("index").toInt(-1)});
            work->hasAudio=!audios.isEmpty();
            if(!queued&&work->hasAudio&&proof.contains("sourceClock16RuntimeFingerprint")){
                const auto admitted=SourceClock16::profile(report,work->digest);
                if(admitted&&duration<=65000&&admitted->durationSamples==duration*16)
                    work->nativeClock16=SourceClock16::observe(work->staged,work->digest,report,work->probe,work->probeDigest,
                        proof.value("sourceClock16RuntimeFingerprint").toString(),duration,fileCurrent);
            }
            QJsonObject runtime;
            if(work->hasAudio){
                const auto markUnavailable=[&](const QString &phase){
                    work->unavailableSpeechPhase=phase;work->audioReceipt={};
                    work->audio={{"status","unavailable"},{"speech",QJsonArray{}}};
                    runtime={{"status","unavailable"},{"pipeline",phase=="speech_not_run"?"not_run":"attempted_unavailable"}};
                };
                if(!approvedLocalSpeech&&!AudioTiming::sourceEvidenceCacheEnabled()){
                    if(!queued)return "独立原声核对未启用。";
                    if(cancelled()||!fileCurrent())return "原片内容待核对。";
                    markUnavailable("speech_not_run");
                }else{
                    AudioTiming::SourceEvidenceOptions options;
                    options.digest=work->digest;options.signature=work->stagedSignature;
                    if(!approvedLocalSpeech)options.cacheDirectory=work->scratch.filePath("audio-cache");
                    options.refresh=true;options.cancelled=cancelled;
                    const auto candidate=approvedLocalSpeech?
                        AudioTiming::freshSourceEvidenceForSelection(work->staged,ranges,options,work->helper):
                        AudioTiming::sourceEvidenceCandidate(work->staged,ranges,options);
                    work->audio=candidate.value("evidence").toObject();work->audioReceipt=candidate.value("receipt").toObject();
                    runtime=work->audioReceipt.value("identity").toObject().value("runtime").toObject();
                    // A genuine producer unavailable result without
                    // observed rows may be retained only as explicit unknown.
                    // A returned receipt (valid or invalid) on this branch
                    // is deliberately discarded, never blessed or hashed.
                    bool noRows=true;
                    for(const auto *key:{"speech","levels","speakers","reviewCandidates","voiceReferences","unverifiedAudioRanges"}){
                        const auto v=work->audio.value(key);
                        noRows&=v.isUndefined()||(v.isArray()&&v.toArray().isEmpty());
                    }
                    if(queued&&!cancelled()&&fileCurrent()&&work->audio.value("status")=="unavailable"&&noRows)
                        markUnavailable("speech_unavailable");
                    else if(runtime.isEmpty()||!AudioTiming::sourceEvidenceReceiptCurrent(work->audioReceipt,work->audio,
                             work->staged,ranges,work->digest,work->stagedSignature))return "原声证据待核对。";
                }
            }else{
                work->audio={{"status","no_audio_track"},{"speech",QJsonArray{}},{"speakerCount",0},{"speakerStatus","no_audio_track"}};
                runtime={{"status","no_audio_track"},{"pipeline","not_run"}};
            }
            const auto runtimeFiles=runtime.value("files").toObject();
            const auto decoder=SourceUnderstanding::hash({{"helper",work->helperDigest},
                {"platform",QSysInfo::kernelType()},{"os",QSysInfo::productVersion()},
                {"architecture",QSysInfo::currentCpuArchitecture()},{"probe",work->probeDigest},
                {"audioDecoder",runtimeFiles.value("decoder")},
                {"visualDecoder",work->visualDecoderDigest.isEmpty()?QJsonValue("native_AVFoundation"):QJsonValue(work->visualDecoderDigest)}});
            const QJsonObject fingerprints{
                {"decoderFingerprint",decoder},{"samplingFingerprint",queued?qOwner.consent.value("samplingPolicyFingerprint"):QJsonValue(SourceUnderstanding::hash(sampling))},
                {"visualFingerprint",SourceUnderstanding::hash({{"version",1},{"route",route},{"helper",work->helperDigest}})},
                {"asrFingerprint",SourceUnderstanding::hash(runtime)},
                {"asrParamsFingerprint",SourceUnderstanding::hash({{"pipeline",runtime.value("pipeline")},{"factVersion",runtime.value("factVersion")}})},
                {"diarizerFingerprint",SourceUnderstanding::hash({{"speaker",runtimeFiles.value("speaker")},
                    {"segmentation",runtimeFiles.value("segmentation")},{"embedding",runtimeFiles.value("embedding")},
                    {"available",runtime.value("diarizerAvailable")},{"status",runtime.value("status")}})},
                {"resampleFingerprint",SourceUnderstanding::hash({{"pipeline",runtime.value("pipeline")},{"decoder",runtimeFiles.value("decoder")}})}};
            work->profile=SourceProfileProbe::profile(report,work->digest,fingerprints);
            if(!SourceUnderstanding::profileValid(work->profile)||!fileCurrent()||
               SourceAudioCache::fileDigest(path,cancelled)!=work->digest||
               SourceAudioCache::fileDigest(work->staged,cancelled)!=work->digest||!fileCurrent())
                return "素材时间基或原片内容待核对。";
            return {};
        }catch(const std::exception&){return "素材识别准备未完成。";}
    }));
    return;
}

// Independent B1 explicit native owner/worker. No legacy queue fallback.
namespace LN=LongSourceNativeHost;
namespace LL=LongSourceRecognition;
namespace {
QJsonObject longPhysicalInventory(const QJsonObject&doc){
    QJsonObject inv;
    for(auto v:doc["assets"].toArray()){
        const auto row=v.toObject();if(!Edit::isImportedAsset(row)||row["kind"]!="video")continue;
        const auto aid=row["id"].toString(),path=row["path"].toString();
        if(!C::id(aid)||inv.contains(aid))return {};
        const auto first=SourceAudioCache::strongFileStamp(path),sig=analysisFileSignature(path);
        const auto bytes=QFileInfo(path).size();
        const auto after=SourceAudioCache::strongFileStamp(path);
        if(first.isEmpty()||sig.isEmpty()||first!=after||bytes<=0||bytes>C::maxSourceBytes)return {};
        inv[aid]=QJsonObject{{"rowHash",C::hash(row)},{"bytes",bytes},{"signature",sig},{"stamp",after}};
    }
    return inv;
}
}
bool Studio::longSourceNativeUiEnabled()const{return sourceUnderstandingEnabled()&&LN::enabled();}
QVariantMap Studio::longSourceNativeConsent()const{
    const auto state=longSourceNativePrepared.value("state").toString();
    auto view=state=="ready"?LN::consentView(longSourceNativePrepared.value("preview").toObject()):QVariantMap{};
    view["state"]=state;return view;
}
QVariantMap Studio::longSourceNativeView()const{
    if(!longSourceNativeUiEnabled())return {};
    const auto pid=current.value("id").toString(),cid=activeConnectionId(),selected=chatModel(cid,false,pid);
    auto&store=const_cast<Store&>(db);
    auto v=LN::progress(store,pid,cid,selected);
    bool videos=false;const auto doc=db.get("documents",pid);
    for(auto x:doc.value("assets").toArray()){const auto a=x.toObject();videos|=Edit::isImportedAsset(a)&&a.value("kind")=="video";}
    const bool busyNow=busy()||SourceRecognitionView::currentQueue(store,pid).active||v.value("active").toBool();
    bool stoppable=false;const auto queue=db.get(LN::pointerSpace,pid).value("queue").toString();
    if(v.value("active").toBool()&&!queue.isEmpty()){
        const auto mid=C::state(store,queue).value("activeOwner").toString();
        for(auto x:db.jobsForMessages({mid})){
            const auto j=db.get("jobs",x.toObject().value("id").toString());
            stoppable|=j.value("projectId")==pid&&j.value("sourceUnderstandingQueue")==queue&&j.value(LN::ownerField)==LN::version&&j.value("status")=="running";
        }
    }
    v["canStop"]=stoppable;
    v["canStart"]=!shuttingDown&&!busyNow&&pid!="home"&&C::id(pid)&&videos&&
        !understandingRoute(db.get("connections",cid),selected).isEmpty();
    v["canResume"]=!busyNow&&v.value("canResume").toBool();
    return v;
}
bool Studio::longSourceNativeAuthorityCurrent(const LongNativeAuthority&a)const{
    if(!a.generation||a.generation!=longSourceNativeAuthorityGeneration||
       longSourceNativeAuthorityGeneration==std::numeric_limits<quint64>::max()||a.config.isEmpty()||a.route.isEmpty())return false;
    try{
        return current.value("id")==a.project&&activeConnectionId()==a.connection&&
            chatModel(a.connection,false,a.project)==a.selected&&
            understandingRoute(db.get("connections",a.connection),a.selected)==a.route&&connectionConfig(a.connection)==a.config;
    }catch(const std::exception&){return false;}
}
void Studio::observeLongSourceNativeAuthority(){
    // Called synchronously at actual native settings/route/project mutation.
    // Invalidate even when the user immediately restores the old value.
    bool changed=longSourceNativePreparedAuthority.generation!=0&&
        !longSourceNativeAuthorityCurrent(longSourceNativePreparedAuthority);
    for(auto it=longSourceNativeOwnerConfigs.cbegin();it!=longSourceNativeOwnerConfigs.cend();++it)
        changed|=!longSourceNativeAuthorityCurrent(it.value());
    const bool rangeChanged=longRangeAuthority.generation!=0&&!longSourceNativeAuthorityCurrent(longRangeAuthority);
    changed|=rangeChanged;
    if(!changed)return;
    if(longRangeAuthority.generation){
        if(longRangeMonitor)longRangeMonitor->cancelled.store(true);
        longRangeRead.reset();longRangeMonitor.reset();longRangeAuthority={};longRangeStatus="stale";
        QTimer::singleShot(0,this,[this]{emit sourceRecognitionChanged();});
    }
    if(longSourceNativeAuthorityGeneration<std::numeric_limits<quint64>::max())++longSourceNativeAuthorityGeneration;
    longSourceNativeOwnerConfigs.clear();
    if(longSourceNativePreparedAuthority.generation){
        ++longSourceNativePreviewEpoch;longSourceNativePreparedAuthority={};
        longSourceNativePrepared={{"state","stale"}};
        QTimer::singleShot(0,this,[this]{emit sourceRecognitionChanged();});
    }
    // No provider call or process cancellation here. Already dispatched
    // helper work may drain, but no new ordinal or stale receipt is admitted.
}
void Studio::retireLongSourceNativeOwner(const QString&pid,const QJsonObject&owner){
    if(owner.value(LN::ownerField)!=LN::version)return;
    const auto mid=owner.value("id").toString(),queue=owner.value("sourceUnderstandingQueue").toString();
    longSourceNativeOwnerConfigs.remove(mid);
    // Covers owner terminal/rejected before a job is created; keep the
    // catalog's exact owner checks and avoid re-retiring paused queues.
    try{
        if(queue=="not_committed"||C::state(db,queue).value("runAllowed")==true)
            pauseSourceUnderstandingQueue({{"projectId",pid},{"messageId",mid},{"sourceUnderstandingQueue",queue},{LN::ownerField,LN::version}},false);
    }catch(const std::exception&){}
}
void Studio::discardLongSourceRecognitionPreview(){
    ++longSourceNativePreviewEpoch;longSourceNativePrepared={};longSourceNativePreparedAuthority={};emit sourceRecognitionChanged();
}
void Studio::prepareLongSourceRecognition(const QString&action){
    discardLongSourceRecognitionPreview();
    if(!longSourceNativeUiEnabled()||(action!="start"&&action!="resume"))return;
    const auto view=longSourceNativeView();
    if(!view.value(action=="resume"?"canResume":"canStart").toBool())return;
    const auto pid=current.value("id").toString(),cid=activeConnectionId(),selected=chatModel(cid,false,pid),token=newId();
    const auto doc=db.get("documents",pid);
    const auto resume=action=="resume"?db.get(LN::pointerSpace,pid).value("queue").toString():QString{};
    if(action=="resume"&&resume.isEmpty())return;
    const auto epoch=longSourceNativePreviewEpoch;
    LongNativeAuthority authority;
    try{authority={pid,cid,selected,understandingRoute(db.get("connections",cid),selected),connectionConfig(cid),longSourceNativeAuthorityGeneration};}
    catch(const std::exception&){return;}
    if(!longSourceNativeAuthorityCurrent(authority))return;
    longSourceNativePreparedAuthority=authority;
    longSourceNativePrepared={{"state","preparing"}};emit sourceRecognitionChanged();
    auto*watch=new QFutureWatcher<QJsonObject>(this);
    connect(watch,&QFutureWatcherBase::finished,this,[this,watch,epoch,pid,cid,selected,token,doc,resume,authority]{
        watch->deleteLater();
        if(shuttingDown||epoch!=longSourceNativePreviewEpoch)return;
        const auto stale=[&]{longSourceNativePreparedAuthority={};longSourceNativePrepared={{"state","stale"}};emit sourceRecognitionChanged();};
        if(!longSourceNativeUiEnabled()||busy()||current.value("id")!=pid||activeConnectionId()!=cid||
           chatModel(cid,false,pid)!=selected||db.get("documents",pid)!=doc||SourceRecognitionView::currentQueue(db,pid).active){stale();return;}
        try{
            if(!longSourceNativeAuthorityCurrent(authority)){stale();return;}
            const auto preview=LN::prepare(db,pid,cid,selected,watch->result(),token,resume);
            if(preview.isEmpty()){stale();return;}
            longSourceNativePrepared={{"state","ready"},{"preview",preview}};emit sourceRecognitionChanged();
        }catch(const std::exception&){stale();}
    });
    watch->setFuture(QtConcurrent::run([doc]{return longPhysicalInventory(doc);}));
}
void Studio::confirmLongSourceRecognition(const QString&token){
    const auto prepared=longSourceNativePrepared,preview=prepared.value("preview").toObject();
    if(prepared.value("state")!="ready")return; // duplicate confirm cannot cancel or replay the consumed token
    // Consume the process-local confirmation token before starting the
    // second physical snapshot; double-click/replay cannot mint a turn.
    const auto epoch=++longSourceNativePreviewEpoch;
    const auto authority=longSourceNativePreparedAuthority;
    longSourceNativePrepared={};
    if(!longSourceNativeUiEnabled()||prepared.value("state")!="ready"||preview.value("token")!=token||busy()||!longSourceNativeAuthorityCurrent(authority)){
        longSourceNativePreparedAuthority={};longSourceNativePrepared={{"state","stale"}};emit sourceRecognitionChanged();return;
    }
    const auto pid=preview.value("project").toString();const auto route=preview.value("route").toObject();
    const auto cid=route.value("connectionId").toString(),selected=route.value("selectedModel").toString();
    const auto resume=preview.value("resume").toObject().value("queueId").toString();
    const auto doc=db.get("documents",pid);
    longSourceNativePrepared={{"state","confirming"}};emit sourceRecognitionChanged();
    auto*watch=new QFutureWatcher<QJsonObject>(this);
    connect(watch,&QFutureWatcherBase::finished,this,[this,watch,epoch,pid,cid,selected,preview,token,resume,doc,authority]{
        watch->deleteLater();
        if(shuttingDown||epoch!=longSourceNativePreviewEpoch)return;
        const auto stale=[&]{longSourceNativePreparedAuthority={};longSourceNativePrepared={{"state","stale"}};emit sourceRecognitionChanged();};
        if(!longSourceNativeUiEnabled()||busy()||current.value("id")!=pid||activeConnectionId()!=cid||
           chatModel(cid,false,pid)!=selected||db.get("documents",pid)!=doc||SourceRecognitionView::currentQueue(db,pid).active){stale();return;}
        QJsonObject fresh;
        try{if(!longSourceNativeAuthorityCurrent(authority)){stale();return;}fresh=LN::prepare(db,pid,cid,selected,watch->result(),token,resume);}catch(const std::exception&){stale();return;}
        const auto mid=newId();auto owner=LN::ownerRecord(preview,fresh,token,mid);
        if(owner.isEmpty()){stale();return;}
        owner["createdAt"]=nowISO();
        const auto nativeCurrent=[this,epoch,pid,cid,selected,doc,authority]{
            if(!longSourceNativeAuthorityCurrent(authority))return false;
            return !shuttingDown&&longSourceNativeUiEnabled()&&longSourceNativePreviewEpoch==epoch&&
                current.value("id")==pid&&activeConnectionId()==cid&&chatModel(cid,false,pid)==selected&&db.get("documents",pid)==doc;
        };
        QString key;
        try{
            if(!nativeCurrent()){stale();return;}
            db.transaction([&]{recordMessage(pid,owner);LN::freeze(db,preview,mid);});
            key=LN::createQueue(db,pid,mid,preview,nativeCurrent);
            if(key.isEmpty())throw StoreError("native long queue unavailable");
            owner["sourceUnderstandingQueue"]=key;
            db.transaction([&]{recordMessage(pid,owner);LN::rememberLinked(db,pid,mid,key,preview,nativeCurrent);});
            longSourceNativeOwnerConfigs.insert(mid,authority);
            longSourceNativePreparedAuthority={};longSourceNativePrepared={};emit sourceRecognitionChanged();emit conversationChanged();dispatchNext(pid);
        }catch(const std::exception&){
            longSourceNativeOwnerConfigs.remove(mid);
            // Retire only this owner/queue, not any older private receipt.
            if(!key.isEmpty())pauseSourceUnderstandingQueue({{"sourceUnderstandingQueue",key},{"messageId",mid},{"projectId",pid},{LN::ownerField,LN::version}},false);
            else pauseSourceUnderstandingQueue({{"sourceUnderstandingQueue","not_committed"},{"messageId",mid},{"projectId",pid},{LN::ownerField,LN::version}},false);
            if(!db.get("chat/"+pid,mid).isEmpty())setMessageStatus(pid,mid,"stopped");
            stale();
        }
    });
    watch->setFuture(QtConcurrent::run([doc]{return longPhysicalInventory(doc);}));
}
void Studio::stopLongSourceRecognition(){
    safe([&]{
        if(!longSourceNativeUiEnabled())return;
        const auto pid=current.value("id").toString(),queue=db.get(LN::pointerSpace,pid).value("queue").toString();
        const auto state=C::state(db,queue);const auto mid=state.value("activeOwner").toString();
        QString job;
        for(auto v:db.jobsForMessages({mid})){
            const auto j=db.get("jobs",v.toObject().value("id").toString());
            if(j.value("projectId")==pid&&j.value("sourceUnderstandingQueue")==queue&&j.value(LN::ownerField)==LN::version&&j.value("status")=="running"){
                require(job.isEmpty(),"长视频识别任务不唯一。");job=j.value("id").toString();
            }
        }
        require(!job.isEmpty(),"长视频识别任务已变化。");
        stopJob(job,false,true);pump();emit sourceRecognitionChanged();
    });
}

struct Studio::LongNativeWork : ManualUnderstandingWork {
    QString job,pid,mid,queue,aid,cid,selected,path,signature,stamp,originalNativeStamp,stagedNativeStamp;
    qint64 duration=0,bytes=0,priorHeldBytes=0;int priorCopies=0;quint64 epoch=0;
    QJsonObject preview,route,runtimePins;
    std::shared_ptr<ProposalSourceProof::Monitor> monitor=std::make_shared<ProposalSourceProof::Monitor>();
    std::shared_ptr<std::atomic_bool> token{monitor,&monitor->cancelled};
    std::shared_ptr<ProposalSourceProof::LiveFile> originalHold,stagedHold;
    LN::StageProof initial;
    std::optional<LN::WorkerAdmission> admission;
    LL::Session session;
    std::function<bool()> nativeCurrent;
    bool cancelled()const{return token->load();}
    bool physicalCurrent()const{
        return !cancelled()&&!signature.isEmpty()&&!stamp.isEmpty()&&analysisFileSignature(path)==signature&&
            SourceAudioCache::strongFileStamp(path)==stamp&&QFileInfo(path).size()==bytes&&
            !stagedSignature.isEmpty()&&!stagedStamp.isEmpty()&&analysisFileSignature(staged)==stagedSignature&&
            SourceAudioCache::strongFileStamp(staged)==stagedStamp&&QFileInfo(staged).size()==bytes&&
            ProposalSourceProof::nativeFileCurrent(originalHold,path,originalNativeStamp)&&
            ProposalSourceProof::nativeFileCurrent(stagedHold,staged,stagedNativeStamp)&&
            !helperStamp.isEmpty()&&SourceAudioCache::strongFileStamp(helper)==helperStamp&&
            !probeStamp.isEmpty()&&SourceAudioCache::strongFileStamp(probe)==probeStamp&&
            understandingVisualDecoder(helper)==visualDecoder&&
            (visualDecoder.isEmpty()||(!visualDecoderStamp.isEmpty()&&SourceAudioCache::strongFileStamp(visualDecoder)==visualDecoderStamp));
    }
    QJsonObject descriptor(bool stage)const{
        return {{"path",stage?staged:path},{"sha256",digest},{"signature",stage?stagedSignature:signature},
            {"objectStamp",stage?stagedNativeStamp:originalNativeStamp},{"bytes",bytes}};
    }
    struct Post {
        LN::FinalProof proof;
        ProposalSourceProof::HeldHash original,staged;
    };
    Post rehash()const{
        Post out;
        if(!physicalCurrent())return out;
        out.original=ProposalSourceProof::hashHeld(descriptor(false),monitor,C::maxSourceBytes);
        out.staged=ProposalSourceProof::hashHeld(descriptor(true),monitor,C::maxSourceBytes);
        if(out.original.result.value("ok")!=true||out.staged.result.value("ok")!=true||!out.original.file||!out.staged.file)return {};
        const auto stop=[this]{return cancelled();};
        const auto hd=SourceAudioCache::stableRuntimeDigest(helper,stop),pd=SourceAudioCache::stableRuntimeDigest(probe,stop),
            vd=visualDecoder.isEmpty()?QString{}:SourceAudioCache::stableRuntimeDigest(visualDecoder,stop);
        if(hd.isEmpty()||pd.isEmpty()||(!visualDecoder.isEmpty()&&vd.isEmpty())||!physicalCurrent())return {};
        const QJsonObject actualPins{{"version",1},{"helper",hd},{"probe",pd},
            {"visualDecoder",vd.isEmpty()?QJsonValue("native_AVFoundation"):QJsonValue(vd)},
            {"platform",QSysInfo::kernelType()},{"os",QSysInfo::productVersion()},{"architecture",QSysInfo::currentCpuArchitecture()}};
        out.proof={out.original.result.value("sha256").toString(),out.staged.result.value("sha256").toString(),
            out.original.result.value("signature").toString(),stamp,out.staged.result.value("signature").toString(),stagedStamp,
            out.original.result.value("bytes").toInteger(),out.staged.result.value("bytes").toInteger(),actualPins,{}};
        return out;
    }
};
void Studio::beginLongSourceNativeQueue(QJsonObject j){
    const auto id=j.value("id").toString(),pid=j.value("projectId").toString(),mid=j.value("messageId").toString(),
        queue=j.value("sourceUnderstandingQueue").toString(),cid=j.value("connectionId").toString(),selected=j.value("requestedModel").toString();
    const auto preview=LN::ownerPreview(db,pid,mid),route=preview.value("route").toObject(),doc=db.get("documents",pid),
        state=C::state(db,queue),ownerRow=db.get("chat/"+pid,mid);
    const auto epoch=epochs.value(id);
    const auto live=[this,id,pid,mid,queue,cid,selected,route,preview,epoch]{
        if(!longSourceNativeAuthorityCurrent(longSourceNativeOwnerConfigs.value(mid)))return false;
        const auto latest=db.get("jobs",id),owner=db.get("chat/"+pid,mid);
        return !shuttingDown&&longSourceNativeUiEnabled()&&activeJobs.contains(id)&&epochs.value(id)==epoch&&
            current.value("id")==pid&&scope()==pid&&activeConnectionId()==cid&&chatModel(cid,false,pid)==selected&&
            understandingRoute(db.get("connections",cid),selected)==route&&
            latest.value("status")=="running"&&latest.value("stage")=="analyze"&&latest.value("sourceUnderstandingQueue")==queue&&
            latest.value(LN::ownerField)==LN::version&&latest.value(LN::proofField)==owner.value(LN::proofField)&&
            owner.value("status")=="running"&&owner.value("sourceUnderstandingQueue")==queue&&
            LN::ownerPreview(db,pid,mid)==preview&&latest.value("ownerProjectRoute").isObject()&&
            latest.value("ownerProjectRoute")==owner.value("ownerProjectRoute")&&
            latest.value("ownerProjectRoute")==LN::ownerRouteCertificate(preview,mid)&&ProjectRoute::jobValid(db,latest)&&!db.hasRoundEdits(pid,id);
    };
    const auto owner=LN::ownerPermit(db,pid,mid,preview,live);
    // Evaluate every admission predicate explicitly. The private diagnostic
    // contains booleans only (no file, credential, prompt, owner or hash).
    const QJsonObject admitted{{"preview",!preview.isEmpty()},{"route",!route.isEmpty()},
        {"ownerMarker",j.value(LN::ownerField)==LN::version},{"ownerFingerprint",j.value(LN::proofField)==ownerRow.value(LN::proofField)},
        {"routeCertificate",j.value("ownerProjectRoute").isObject()&&j.value("ownerProjectRoute")==ownerRow.value("ownerProjectRoute")&&
            j.value("ownerProjectRoute")==LN::ownerRouteCertificate(preview,mid)},
        {"analysisOnly",j.value("analysisOnly")==true},{"adviceOnly",j.value("adviceOnly")==true},
        {"prompt",j.value("prompt")==ownerRow.value("text")},{"analysisRequest",j.value("analysisRequest")==QJsonObject{{"allImported",true}}},
        {"noExport",j.value("wantsExport")==false},{"noTimelineEdit",j.value("requiresTimelineEdit")==false},
        {"noManager",!j.value("manager").toBool()},{"noBatch",!j.value("batch").toBool()},
        {"commandsArray",j.value("commands").isArray()},{"commandsEmpty",j.value("commands").toArray().isEmpty()},
        {"attachmentsEmpty",j.value("attachments").toArray().isEmpty()},{"sourcePathsEmpty",j.value("sourcePaths").toArray().isEmpty()},
        {"activeOwner",state.value("activeOwner")==mid},{"runAllowed",state.value("runAllowed")==true},
        {"projectPointer",db.get(LN::pointerSpace,pid)==QJsonObject{{"project",pid},{"queue",queue}}},
        {"ownerPermit",owner.permit.current()},{"grantCurrent",LL::grantCurrent(db,queue,owner)}};
    bool allAdmitted=true;for(auto it=admitted.constBegin();it!=admitted.constEnd();++it)allAdmitted&=it.value()==true;
    if(!allAdmitted){
        Diagnostics::record("long_source.native_admission_denied",admitted,Diagnostics::Level::Warning);
        failJob(id,"长视频识别授权待核对。");return;
    }
    if(sourceAudioCancels.contains(id))return;
    // Choose the next imported source in the actual owner document order,
    // never a model-supplied asset. Older committed chunks remain current.
    QJsonObject row;
    const auto inventory=preview.value("inventory").toObject();
    for(auto v:doc.value("assets").toArray()){
        const auto a=v.toObject();const auto aid=a.value("id").toString(),status=C::item(state,aid).value("state").toString();
        if(!inventory.contains(aid))continue;
        if(status=="ready"||status=="queued"){row=a;break;}
        if(status=="running"){failJob(id,"长视频识别中断，请重新授权。");return;}
    }
    if(row.isEmpty()){
        auto terminal=db.get("jobs",id);const auto view=LN::progress(db,pid,cid,selected);
        const auto counters=view.value("counts").toMap();
        const int captured=view.value("capturedPoints").toInt(),complete=counters.value("complete").toInt();
        auto summary=QJsonObject::fromVariantMap(view);
        summary["active"]=false;summary["canStop"]=false;
        terminal["longSourceNativeSummary"]=summary;
        const bool incomplete=view.value("status").toString()=="stale"||counters.value("partial").toInt()+counters.value("unknown").toInt()+
            counters.value("failed").toInt()+counters.value("interrupted").toInt()+counters.value("unsupported").toInt()+
            counters.value("unbound").toInt()+counters.value("queued").toInt()>0||view.value("unsupportedNonVideo").toInt()>0;
        terminal["reply"]=QStringLiteral("已记录 %1 段、%2 个抽帧观察；未观察时刻未知。").arg(complete).arg(captured);
        terminal["wantsExport"]=false;terminal["requiresTimelineEdit"]=false;
        pauseSourceUnderstandingQueue(terminal,false);
        if(incomplete||captured==0){
            terminal["outcomeNotVerified"]=true;updateJob(terminal);
            failJob(id,captured>0?QStringLiteral("部分画面已记录，待核对。"):QStringLiteral("没有可核对的画面。"));return;
        }
        finishJob(terminal);emit sourceRecognitionChanged();return;
    }
    auto work=std::make_shared<LongNativeWork>();
    work->job=id;work->pid=pid;work->mid=mid;work->queue=queue;work->aid=row.value("id").toString();
    work->cid=cid;work->selected=selected;work->preview=preview;work->route=route;work->epoch=epoch;
    const auto oldStats=j.value("longSourceNativeStats").toObject();
    work->priorHeldBytes=oldStats.value("heldBytesHashed").toInteger();work->priorCopies=oldStats.value("stagedCopies").toInt();
    work->path=row.value("path").toString();work->duration=row.value("durationMs").toInteger(-1);
    const auto inv=inventory.value(work->aid).toObject();
    work->signature=inv.value("signature").toString();work->stamp=inv.value("stamp").toString();work->bytes=inv.value("bytes").toInteger(-1);
    work->digest=row.value("contentId").toString();work->helper=QFileInfo(helperPath()).canonicalFilePath();
    work->probe=QFileInfo(AudioTiming::executable("ffprobe")).canonicalFilePath();work->visualDecoder=understandingVisualDecoder(work->helper);
    const auto token=work->token;
    sourceAudioCancels.insert(id,token);
    work->nativeCurrent=[this,id,token,live]{return !token->load()&&sourceAudioCancels.value(id)==token&&live();};
    j["analysisAssetId"]=work->aid;j["phase"]="核对长视频原片";j["longSourceNativeStage"]="staging";updateJob(j);
    const auto fail=[this,id,work](const QString&why){
        if(activeJobs.contains(id)&&epochs.value(id)==work->epoch){failJob(id,why);emit sourceRecognitionChanged();}
    };
    if(!LN::workerCurrent(db,id,pid,mid,queue,work->aid,preview,work->nativeCurrent)||
       !C::fingerprint(work->digest)||work->duration<=0||work->bytes<=0||work->helper.isEmpty()||work->probe.isEmpty()){
        fail("长视频识别范围待核对。");return;
    }
    auto*watch=new QFutureWatcher<QString>(this);
    connect(watch,&QFutureWatcherBase::finished,this,[this,watch,work,fail]{
        watch->deleteLater();if(work->cancelled()||!activeJobs.contains(work->job)||epochs.value(work->job)!=work->epoch)return;
        try{
            const auto error=watch->result();
            if(!LN::workerCurrent(db,work->job,work->pid,work->mid,work->queue,work->aid,work->preview,work->nativeCurrent)){
                fail("长视频识别范围已变化。");return;
            }
            if(error=="unsupported_stream"&&work->physicalCurrent()){
                auto saved=db.get("jobs",work->job);auto stats=saved.value("longSourceNativeStats").toObject();
                stats["stagedCopies"]=work->priorCopies+1;stats["heldBytesHashed"]=work->priorHeldBytes+work->monitor->bytesRead.load();
                saved["longSourceNativeStats"]=stats;updateJob(saved);
                // Actual probe proved this unsupported lane; no visual
                // lease/POST has been reserved.
                const auto owner=LN::ownerPermit(db,work->pid,work->mid,work->preview,[work]{return work->nativeCurrent()&&work->physicalCurrent();});
                if(!C::unsupported(db,work->queue,LL::qualifiedOwner(db,owner,work->queue),
                    C::state(db,work->queue).value("generation").toInteger(-1),work->aid,"unsupported_stream")){
                    fail("素材流待核对。");return;
                }
                releaseSourceAnalysis(work->job);emit sourceRecognitionChanged();queueAdvance(work->job);return;
            }
            if(!error.isEmpty()||!work->physicalCurrent()||
               QFileInfo(helperPath()).canonicalFilePath()!=work->helper||QFileInfo(AudioTiming::executable("ffprobe")).canonicalFilePath()!=work->probe){
                fail("原片或识别组件待核对。");return;
            }
            auto saved=db.get("jobs",work->job);auto stats=saved.value("longSourceNativeStats").toObject();
            stats["stagedCopies"]=work->priorCopies+1;stats["heldBytesHashed"]=work->priorHeldBytes+work->monitor->bytesRead.load();
            saved["longSourceNativeStats"]=stats;updateJob(saved);
            std::weak_ptr<LongNativeWork> weak=work;
            work->initial.heldCurrent=[weak]{const auto w=weak.lock();return w&&w->physicalCurrent();};
            work->admission=LN::admitWorker(db,work->job,work->pid,work->mid,work->queue,work->aid,
                work->preview,work->initial,work->nativeCurrent);
            if(!work->admission||!work->session.admit(db,work->queue,work->admission->owner,work->admission->source,
                work->admission->profile,work->admission->generation)){
                fail("长视频分段范围待核对。");return;
            }
            runLongSourceNativeChunk(work);
        }catch(const std::exception&){fail("长视频识别准备未完成。");}
    });
    const auto expectedDigest=work->digest;
    watch->setFuture(QtConcurrent::run([work,expectedDigest]()->QString{
        try{
            const auto cancelled=[work]{return work->cancelled();};
            if(cancelled()||QFileInfo(work->path).size()!=work->bytes||analysisFileSignature(work->path)!=work->signature||
               SourceAudioCache::strongFileStamp(work->path)!=work->stamp)return "source_changed";
            work->originalNativeStamp=ProposalSourceProof::nativeFileStamp(work->path);
            work->originalHold=ProposalSourceProof::holdNativeFile(work->path,work->originalNativeStamp);
            if(!work->originalHold||!copyUnderstandingSource(*work,work->path,work->signature,work->stamp,cancelled)||
               work->digest!=expectedDigest||!ProposalSourceProof::nativeFileCurrent(work->originalHold,work->path,work->originalNativeStamp))return "source_changed";
            work->stagedNativeStamp=ProposalSourceProof::nativeFileStamp(work->staged);
            auto original=ProposalSourceProof::hashHeld(work->descriptor(false),work->monitor,C::maxSourceBytes);
            auto staged=ProposalSourceProof::hashHeld(work->descriptor(true),work->monitor,C::maxSourceBytes);
            if(original.result.value("ok")!=true||staged.result.value("ok")!=true||!original.file||!staged.file||
               original.result.value("sha256")!=expectedDigest||staged.result.value("sha256")!=expectedDigest)return "source_changed";
            work->originalHold=original.file;work->stagedHold=staged.file;
            work->helperStamp=SourceAudioCache::strongFileStamp(work->helper);work->probeStamp=SourceAudioCache::strongFileStamp(work->probe);
            work->helperDigest=SourceAudioCache::stableRuntimeDigest(work->helper,cancelled);
            work->probeDigest=SourceAudioCache::stableRuntimeDigest(work->probe,cancelled);
#ifdef Q_OS_WIN
            if(work->visualDecoder.isEmpty())return "runtime_unavailable";
            work->visualDecoderStamp=SourceAudioCache::strongFileStamp(work->visualDecoder);
            work->visualDecoderDigest=SourceAudioCache::stableRuntimeDigest(work->visualDecoder,cancelled);
            if(work->visualDecoderDigest.isEmpty())return "runtime_unavailable";
#endif
            if(work->helperDigest.isEmpty()||work->probeDigest.isEmpty()||!work->physicalCurrent())return "runtime_unavailable";
            work->runtimePins={{"version",1},{"helper",work->helperDigest},{"probe",work->probeDigest},
                {"visualDecoder",work->visualDecoderDigest.isEmpty()?QJsonValue("native_AVFoundation"):QJsonValue(work->visualDecoderDigest)},
                {"platform",QSysInfo::kernelType()},{"os",QSysInfo::productVersion()},{"architecture",QSysInfo::currentCpuArchitecture()}};
            const auto current=[work]{return work->physicalCurrent();};
            SourceProfileProbe::Options opt;opt.ffprobe=work->probe;opt.ffprobeSha256=work->probeDigest;
            opt.sourceSha256=expectedDigest;opt.current=current;opt.cancelled=cancelled;
            const auto report=SourceProfileProbe::inspect(work->staged,opt);
            if(!current()||report.value("status")!="metadata_observed")return "probe_unavailable";
            work->profile=LN::profile(report,work->runtimePins,work->preview.value("consent").toObject(),expectedDigest,work->duration);
            if(work->profile.isEmpty())return "unsupported_stream";
            work->initial={expectedDigest,expectedDigest,work->signature,work->stamp,work->stagedSignature,work->stagedStamp,
                work->bytes,work->bytes,report,work->runtimePins,{}};
            return current()?QString{}:QStringLiteral("source_changed");
        }catch(const std::exception&){return "prepare_failed";}
    }));
}

void Studio::runLongSourceNativeChunk(const std::shared_ptr<LongNativeWork>&work){
    const auto id=work->job;
    const auto live=[this,work]{
        return work->physicalCurrent()&&work->nativeCurrent()&&
            QFileInfo(helperPath()).canonicalFilePath()==work->helper&&
            QFileInfo(AudioTiming::executable("ffprobe")).canonicalFilePath()==work->probe&&
            LN::workerCurrent(db,work->job,work->pid,work->mid,work->queue,work->aid,work->preview,work->nativeCurrent);
    };
    const auto fail=[this,work](const QString&why,const QString&reason,const C::Lease&lease=C::Lease{}){
        if(work->cancelled()||!activeJobs.contains(work->job)||epochs.value(work->job)!=work->epoch)return;
        // A stale source/owner may no longer resolve fail() under the
        // original lease. Generic queue recovery retires only that
        // active owner/lease, and never refunds reserved POSTs.
        if(lease)try{work->session.fail(lease,reason);}catch(const std::exception&){}
        failJob(work->job,why);emit sourceRecognitionChanged();
    };
    if(!live()||!work->admission){fail("长视频识别范围已变化。","source_changed");return;}
    const int ordinal=work->session.nextOrdinal();
    if(ordinal<0){
        const auto item=C::item(C::state(db,work->queue),work->aid);const auto chunks=item.value("chunks").toArray();
        bool complete=!chunks.isEmpty();
        for(auto v:chunks){
            const auto c=v.toObject();
            complete&=QStringList{"complete","partial","unknown"}.contains(c.value("state").toString())&&C::fingerprint(c.value("receiptId").toString());
        }
        if(!complete){fail("长视频识别待重新授权。","verification_failed");return;}
        // All intervals of this source have committed processing receipts;
        // no new inference or blanket semantic coverage claim.
        releaseSourceAnalysis(id);emit sourceRecognitionChanged();queueAdvance(id);return;
    }
    auto job=db.get("jobs",id);job["phase"]="核对分段原片";job["longSourceNativeStage"]="prehash";
    job["longSourceNativeOrdinal"]=ordinal;updateJob(job);
    // Fresh held-byte proof before every ordinal; do not reuse a stale
    // full-file hash merely because preceding chunk was successful.
    auto*pre=new QFutureWatcher<LongNativeWork::Post>(this);
    connect(pre,&QFutureWatcherBase::finished,this,[this,pre,work,live,fail,ordinal]{
        pre->deleteLater();
        if(work->cancelled()||!activeJobs.contains(work->job)||epochs.value(work->job)!=work->epoch)return;
        try{
            auto qualified=pre->result();
            const auto first=qualified.original.file,second=qualified.staged.file;
            qualified.proof.current=[work,first,second]{return work->physicalCurrent()&&
                ProposalSourceProof::nativeFileCurrent(first,work->path,work->originalNativeStamp)&&
                ProposalSourceProof::nativeFileCurrent(second,work->staged,work->stagedNativeStamp);};
            if(!live()||!LN::finalProofCurrent(work->initial,qualified.proof)||work->session.nextOrdinal()!=ordinal){
                fail("分段原片已变化。","source_changed");return;
            }
            QJsonObject connection=longSourceNativeOwnerConfigs.value(work->mid).config;
            if(connection.isEmpty()||!live()){fail("视觉模型连接不可用。","unavailable");return;}
            connection["model"]=work->selected;connection["vision"]=true;connection["visionModel"]=work->route.value("visionModel");
            connection["sessionId"]=work->job;
            const auto lease=work->session.reserve(ordinal);
            if(!lease){fail("分段预算或授权待核对。","unavailable");return;}
            const auto plan=work->session.activePlan(),sampling=plan.value("sampling").toObject();
            const QJsonArray ranges{C::span({plan.value("startMs").toInteger(-1),plan.value("endMs").toInteger(-1)})};
            if(plan.isEmpty()||!live()||!LN::finalProofCurrent(work->initial,qualified.proof)||
               !work->session.phase(lease,"visual")){
                fail("分段画面授权待核对。","verification_failed",lease);return;
            }
            auto job=db.get("jobs",work->job);job["phase"]="识别长视频抽帧";job["longSourceNativeStage"]="visual";
            job["longSourceNativeOrdinal"]=ordinal;
            // Numeric diagnostics only; never source/staged path, token or
            // raw bytes in generic job history.
            auto stats=job.value("longSourceNativeStats").toObject();
            stats["stagedCopies"]=work->priorCopies+1;
            stats["heldBytesHashed"]=work->priorHeldBytes+work->monitor->bytesRead.load();
            stats["reservedPosts"]=C::state(db,work->queue).value("usedRemotePosts");
            job["longSourceNativeStats"]=stats;
            updateJob(job);emit sourceRecognitionChanged();
            if(!live()||!LN::finalProofCurrent(work->initial,qualified.proof)||
               !C::leaseCurrent(db,lease,LL::qualifiedOwner(db,work->admission->owner,work->queue),work->admission->source)){
                fail("分段画面授权已变化。","source_changed",lease);return;
            }
            // Existing visual helper/provider strips raw local path and
            // stable identities before sending bounded JPEG/frame plan.
            // Staged path, source/profile key and cache stay private to
            // trusted local helper; no peer source, ASR, or timeline data.
            const QJsonObject request{{"op","analyze"},{"multimodalEvidenceVersion",1},{"path",work->staged},
                {"assetKind","video"},{"sourceRanges",ranges},{"durationMs",work->duration},{"sourceStudy",false},
                {"sampling",sampling},{"sourceKey",SourceUnderstanding::hash({{"source",work->digest},{"profile",work->profile}})},
                {"cacheDir",work->scratch.filePath("visual-cache")},{"connection",connection}};
            launchWorker(work->job,request,[this,work,live,fail,lease,plan,sampling,ranges](QJsonObject result,QString err){
                if(work->cancelled()||!activeJobs.contains(work->job)||epochs.value(work->job)!=work->epoch)return;
                logUsage(result,{{"id",work->job},{"projectId",work->pid},{"connectionId",work->cid},
                    {"model",work->route.value("visionModel")}},"analysis");
                if(!err.isEmpty()||!live()){fail("长视频抽帧未完成。",err.isEmpty()?"source_changed":"provider_failed",lease);return;}
                auto data=result.value("analysis").toObject();
                const auto usage=result.value("usage").toObject();qint64 posts;
                if(!C::n(usage.value("remoteRequests"),posts,C::remoteReservation(plan))||posts<=0||
                   !understoodVisualCurrent(data,sampling,work->route.value("visionModel").toString())||
                   (data.contains("hasAudio")&&data.value("hasAudio")!=false)||
                   (!data.value("audio").isUndefined()&&!data.value("audio").toObject().isEmpty())||
                   (data.contains("durationMs")&&data.value("durationMs")!=work->duration)){
                    fail("分段画面时间或来源待核对。","verification_failed",lease);return;
                }
                // B1 requires exact actual rational timestamp for each
                // captured sample; an unavailable timestamp does not get
                // invented or silently count as a verified time point.
                for(auto v:data.value("segments").toArray())if(v.toObject().value("visualSampleIdentity").toObject().value("timestamp").toObject().value("status")!="exact"){
                    fail("抽帧时间待核对。","verification_failed",lease);return;
                }
                data["audio"]=QJsonObject{{"status","no_audio_track"},{"speech",QJsonArray{}}};data["durationMs"]=work->duration;
                const auto compact=MultimodalEvidence::build(data,ranges,0);
                if(compact.value("status")!="observations_only"){
                    fail("分段观察证据待核对。","verification_failed",lease);return;
                }
                auto*post=new QFutureWatcher<LongNativeWork::Post>(this);
                auto job=db.get("jobs",work->job);job["phase"]="复核分段原片";job["longSourceNativeStage"]="posthash";updateJob(job);
                connect(post,&QFutureWatcherBase::finished,this,[this,post,work,live,fail,lease,plan,ranges,data,posts]{
                    post->deleteLater();
                    if(work->cancelled()||!activeJobs.contains(work->job)||epochs.value(work->job)!=work->epoch)return;
                    try{
                        auto checked=post->result();const auto first=checked.original.file,second=checked.staged.file;
                        checked.proof.current=[work,first,second]{return work->physicalCurrent()&&
                            ProposalSourceProof::nativeFileCurrent(first,work->path,work->originalNativeStamp)&&
                            ProposalSourceProof::nativeFileCurrent(second,work->staged,work->stagedNativeStamp);};
                        const auto finalCurrent=[&]{return live()&&LN::finalProofCurrent(work->initial,checked.proof);};
                        const auto current=[&]{return finalCurrent()&&
                            C::leaseCurrent(db,lease,LL::qualifiedOwner(db,work->admission->owner,work->queue),work->admission->source);};
                        if(!current()){fail("分段原片或组件已变化。","source_changed",lease);return;}
                        const auto ref=SourceAnalysis::save(db,work->digest,ranges,data,
                            "sourceUnderstanding/v1/long/"+lease.token,work->signature,false,false);
                        SourceUnderstanding::Grant grant{work->pid,work->mid,work->aid,work->digest,work->profile,ranges,{ref},current};
                        const auto chunk=SourceUnderstanding::publish(db,grant,ref,ranges.first().toObject());
                        if(chunk.isEmpty()||!current()){fail("分段证据待核对。","verification_failed",lease);return;}
                        // Current callbacks deliberately remain live through
                        // the actual immutable raw/derived receipt CAS.
                        const C::ProducerProof produced{ref,chunk,C::hash(plan),C::hash(work->runtimePins),{},lease.token,
                            work->digest,C::hash(work->profile),work->admission->source.configurationFingerprint,finalCurrent};
                        if(!work->session.phase(lease,"fusion")||!work->session.commit(lease,produced)){
                            fail("分段证据未能完整保存。","verification_failed",lease);return;
                        }
                        auto saved=db.get("jobs",work->job);auto stats=saved.value("longSourceNativeStats").toObject();
                        stats["committedVisualPosts"]=stats.value("committedVisualPosts").toInteger()+posts;
                        stats["heldBytesHashed"]=work->priorHeldBytes+work->monitor->bytesRead.load();
                        stats["reservedPosts"]=C::state(db,work->queue).value("usedRemotePosts");
                        saved["longSourceNativeStats"]=stats;saved["longSourceNativeStage"]="committed";
                        saved["phase"]="已记录分段抽帧";updateJob(saved);emit sourceRecognitionChanged();
                        // Schedule after actual receipt commit. A stop at
                        // this boundary preserves the current pointer and
                        // prevents a next lease/POST.
                        QTimer::singleShot(0,this,[this,work]{if(!work->cancelled()&&activeJobs.contains(work->job)&&epochs.value(work->job)==work->epoch)
                            runLongSourceNativeChunk(work);});
                    }catch(const std::exception&){fail("分段证据保存待核对。","verification_failed",lease);}
                });
                post->setFuture(QtConcurrent::run([work]{return work->rehash();}));
            });
        }catch(const std::exception&){fail("长视频分段待核对。","verification_failed");}
    });
    pre->setFuture(QtConcurrent::run([work]{return work->rehash();}));
}

// Local, explicit range read. This never activates a historical producer,
// creates a chat/job row, sends a model request, or grants editing authority.
namespace {
bool longRangeEnabled(){
    return qEnvironmentVariableIntValue("ANTCUT_LONG_SOURCE_RANGE_READ_ENABLE")==1;
}
// Bounded fixed boolean predicates only; do not include IDs, paths,
// timestamps, values, model content or any other private record.
struct LongRangeChecks {
    QString event;bool enabled;QJsonObject flags;
    bool pass(const char*name,bool ok){flags[name]=ok;return ok;}
    ~LongRangeChecks(){if(enabled)Diagnostics::record(event,flags);}
};
struct LongRangeBinding {
    QString project,asset,queue,owner,job,catalog;
    QJsonObject doc,preview,originPreview,manifest,state,ownerRow,terminalJob,cat,row,descriptor,profile,index;
    QJsonArray ranges;
    QList<QJsonObject> selectedPlans;
    QList<QString> selectedIds;
};
std::optional<LongRangeBinding> bindLongRange(Store&db,const QString&pid,const QString&aid,
        qint64 start,qint64 end,const QJsonObject&route,bool diagnostic=false){
    LongRangeChecks checks{"long_source.range_bind",diagnostic,{}};
    if(!checks.pass("request",longRangeEnabled()&&LN::enabled()&&C::id(pid)&&pid!="home"&&C::id(aid)&&
       start>=0&&end>start&&end-start<=120000&&!route.isEmpty()))return std::nullopt;
    LongRangeBinding b;b.project=pid;b.asset=aid;
    b.doc=db.get("documents",pid);
    if(!checks.pass("document",!b.doc.isEmpty()&&C::actualDocument(db,pid,b.doc["revision"].toInteger(-1))==b.doc))return std::nullopt;
    b.row=C::assetRow(b.doc,aid);
    if(!checks.pass("assetRange",b.row["kind"]=="video"&&C::num(b.row["durationMs"],1,MultimodalEvidence::maxTime)&&
       end<=b.row["durationMs"].toInteger()))return std::nullopt;
    b.ranges=QJsonArray{C::span({start,end})};
    const auto pointer=db.get(LN::pointerSpace,pid);
    b.queue=pointer["queue"].toString();
    if(!checks.pass("pointer",C::fingerprint(b.queue)&&pointer==QJsonObject{{"project",pid},{"queue",b.queue}}))return std::nullopt;
    b.manifest=C::manifest(db,b.queue);b.state=C::state(db,b.queue);
    // recoverCold intentionally leaves runAllowed=true when a successful
    // queue has no pending ordinals. This boolean does not establish any
    // live permission; terminal authority/quiescence must be proved below.
    if(!checks.pass("historicalQueue",b.manifest["project"]==pid&&b.state["runAllowed"].isBool()&&
       b.manifest["revision"]==b.doc["revision"]))return std::nullopt;
    b.owner=b.state["activeOwner"].toString();b.ownerRow=C::ownerRow(db,pid,b.owner);
    b.preview=LN::ownerPreview(db,pid,b.owner);
    b.originPreview=LN::ownerPreview(db,pid,b.manifest["owner"].toString());
    LN::Counts counts;
    const auto lc=b.preview["consent"].toObject(),inventory=b.preview["inventory"].toObject();
    const auto consent=lc["catalogConsent"].toObject(),physical=inventory[aid].toObject();
    if(!checks.pass("historicalOwner",!(b.ownerRow["status"]!="done"||b.ownerRow["sourceUnderstandingQueue"]!=b.queue||
       b.preview.isEmpty()||b.originPreview.isEmpty()||b.preview["project"]!=pid||
       b.preview["route"]!=route||b.originPreview["route"]!=route||
       b.originPreview["consent"]!=lc||b.originPreview["inventory"]!=inventory||
       b.preview["basis"]!=C::ownerBasisFor(b.doc)||b.originPreview["basis"]!=b.preview["basis"]||
       !LN::historicalDocumentCurrent(b.preview,b.doc)||!LN::historicalDocumentCurrent(b.originPreview,b.doc)||
       !LN::inventoryValid(b.doc,inventory,lc,counts)||LN::counts(counts)!=b.preview["counts"]||
       b.manifest["consent"]!=consent||physical["rowHash"]!=C::hash(b.row))))return std::nullopt;
    // Historical envelope checks only; no live producer callback or resume
    // permit is restored from the durable row. The new read is local and
    // independently qualified by the explicit native invocation + held SHA.
    const LL::Owner historical{{pid,b.owner,b.doc["revision"].toInteger(),consent,[]{return true;}},
        lc,LN::byteManifest(inventory)};
    if(!checks.pass("sealedGrant",LL::outerCurrent(db,historical)&&LL::grantCurrent(db,b.queue,historical)&&
       C::manifestCurrent(db,b.manifest,historical.permit)))return std::nullopt;
    for(auto value:db.jobsForMessages({b.owner})){
        const auto j=db.get("jobs",value.toObject()["id"].toString());
        if(j["projectId"]!=pid||j["messageId"]!=b.owner||j["sourceUnderstandingQueue"]!=b.queue)continue;
        if(!checks.pass("terminalJob",!(!b.job.isEmpty()||j["status"]!="completed"||j["outcomeNotVerified"]==true||j["analysisOnly"]!=true||
           j["adviceOnly"]!=true||j["wantsExport"]!=false||j["requiresTimelineEdit"]!=false||
           j[LN::ownerField]!=LN::version||j[LN::proofField]!=b.ownerRow[LN::proofField]||
           j["ownerProjectRoute"]!=b.ownerRow["ownerProjectRoute"]||!ProjectRoute::jobValid(db,j)||
           !j["commands"].isArray()||!j["commands"].toArray().isEmpty()||db.hasRoundEdits(pid,j["id"].toString()))))return std::nullopt;
        b.job=j["id"].toString();b.terminalJob=j;
    }
    if(!checks.pass("uniqueTerminalJob",!b.job.isEmpty()))return std::nullopt;
    const auto summary=b.terminalJob["longSourceNativeSummary"].toObject(),summaryCounts=summary["counts"].toObject();
    const QJsonValue expectedCount=b.preview.value("counts").toObject().value("chunks");
    bool completeSummary=summary["active"]==false&&summary["canStop"]==false&&summary["canResume"]==false&&
        summary["visualOnly"]==true&&summary["coverage"]=="sample_points_only"&&summary["unsupportedNonVideo"]==0&&
        summary["totalChunks"]==expectedCount&&summaryCounts["complete"]==expectedCount&&
        C::num(summary["capturedPoints"],1,C::maxQueueFrames);
    for(const auto key:{"failed","interrupted","partial","queued","running","unbound","unknown","unsupported"})
        completeSummary&=summaryCounts[key]==0;
    if(!checks.pass("terminalSummary",completeSummary))return std::nullopt;
    // Completed owner and job are necessary but insufficient: ensure every
    // imported manifest asset is terminal, the exact immutable partition is
    // in the state and matching inactive catalogue, and no token remains.
    // Only selected raw receipts are subsequently read, independently.
    const auto allItems=b.state["items"].toObject(),manifestAssets=b.manifest["assets"].toObject();
    bool quiescent=!allItems.isEmpty()&&allItems.keys()==manifestAssets.keys()&&allItems.keys()==inventory.keys();
    int totalChunks=0;
    for(auto it=allItems.begin();quiescent&&it!=allItems.end();++it){
        const auto value=it.value().toObject(),row=C::assetRow(b.doc,it.key()),profile=value["profile"].toObject();
        const auto catalogKey=value["catalogKey"].toString(),digest=row["contentId"].toString();
        const C::SourcePermit p{it.key(),digest,consent["configurationFingerprint"].toString(),profile,
            inventory[it.key()].toObject()["bytes"].toInteger(-1),[]{return true;}};
        const auto catalogue=db.get(C::catalogSpace,catalogKey);
        const auto planned=LL::plans(lc,profile,row["durationMs"].toInteger()),actual=value["chunks"].toArray();
        const auto pointers=catalogue["pointers"].toArray();
        quiescent=value["state"]=="complete"&&value["digest"]==digest&&!value.contains("localBinding")&&
            !value.contains("localPlan")&&C::sourceValid(p,consent)&&row["kind"]=="video"&&profile["audioStream"].isNull()&&
            catalogKey==C::catalogKey(pid,it.key(),C::hash(row),p)&&C::catalogMatches(catalogue,pid,C::hash(row),p)&&
            catalogue["active"].isObject()&&catalogue["active"].toObject().isEmpty()&&C::pointersValid(pointers)&&
            !planned.isEmpty()&&planned.size()==actual.size()&&planned.size()==pointers.size();
        for(qsizetype i=0;quiescent&&i<planned.size();++i){
            const auto plan=planned.at(i).toObject(),chunk=actual.at(i).toObject(),pointer=pointers.at(i).toObject();
            const auto receiptId=chunk["receiptId"].toString();
            quiescent=chunk["state"]=="complete"&&!chunk.contains("token")&&!chunk.contains("catalogGeneration")&&
                !chunk.contains("catalogStateHash")&&chunk["plan"]==plan&&chunk["planFingerprint"]==C::hash(plan)&&
                C::fingerprint(receiptId)&&pointer==QJsonObject{{"startMs",plan["startMs"]},{"endMs",plan["endMs"]},{"receiptId",receiptId}};
        }
        totalChunks+=int(planned.size());
    }
    if(!checks.pass("quiescentCompletePartition",quiescent&&expectedCount==QJsonValue(totalChunks)))return std::nullopt;
    const auto item=C::item(b.state,aid),asset=C::descriptor(b.manifest,aid);
    const auto digest=b.row["contentId"].toString();
    b.profile=item["profile"].toObject();b.catalog=item["catalogKey"].toString();
    const auto bytes=physical["bytes"].toInteger(-1);
    const C::SourcePermit permit{aid,digest,consent["configurationFingerprint"].toString(),b.profile,bytes,[]{return true;}};
    if(!checks.pass("selectedProfile",!(asset["rowHash"]!=C::hash(b.row)||item["digest"]!=digest||item["state"]!="complete"||
       !C::sourceValid(permit,consent)||!b.profile["audioStream"].isNull()||
       b.catalog!=C::catalogKey(pid,aid,C::hash(b.row),permit))))return std::nullopt;
    b.cat=db.get(C::catalogSpace,b.catalog);
    const auto pointers=b.cat["pointers"].toArray(),chunks=item["chunks"].toArray();
    const auto plans=LL::plans(lc,b.profile,b.row["durationMs"].toInteger());
    if(!checks.pass("selectedCatalogue",!(!C::catalogMatches(b.cat,pid,C::hash(b.row),permit)||!b.cat["active"].toObject().isEmpty()||
       !C::pointersValid(pointers)||plans.isEmpty()||chunks.size()!=plans.size()||pointers.size()!=plans.size())))return std::nullopt;
    for(qsizetype i=0;i<plans.size();++i){
        const auto p=plans.at(i).toObject(),ch=chunks.at(i).toObject(),ptr=pointers.at(i).toObject();
        const auto rid=ch["receiptId"].toString();
        if(ch["plan"]!=p||ch["planFingerprint"]!=C::hash(p)||ch["state"]!="complete"||
           !C::fingerprint(rid)||ptr!=QJsonObject{{"startMs",p["startMs"]},{"endMs",p["endMs"]},{"receiptId",rid}})return std::nullopt;
        if(p["startMs"].toInteger()<end&&start<p["endMs"].toInteger()){
            b.selectedPlans.append(p);b.selectedIds.append(rid);
        }
    }
    if(!checks.pass("selectedReferences",!b.selectedIds.isEmpty()&&b.selectedIds.size()<=8))return std::nullopt;
    const SourceUnderstanding::Grant indexIdentity{pid,b.owner,aid,digest,b.profile,b.ranges,{},{}};
    b.index=db.get(SourceUnderstanding::indexSpace,SourceUnderstanding::indexKey(indexIdentity));
    if(!checks.pass("index",!b.index.isEmpty()))return std::nullopt;
    // The path is taken exclusively from the selected current asset row;
    // nothing caller/model supplied is interpreted as a filesystem path.
    const auto path=b.row["path"].toString(),stamp=ProposalSourceProof::nativeFileStamp(path);
    if(!checks.pass("physical",!path.isEmpty()&&!stamp.isEmpty()&&QFileInfo(path).size()==bytes&&
       analysisFileSignature(path)==physical["signature"]&&SourceAudioCache::strongFileStamp(path)==physical["stamp"]))return std::nullopt;
    b.descriptor={{"path",path},{"sha256",digest},{"bytes",bytes},{"signature",physical["signature"]},{"objectStamp",stamp}};
    return b;
}
bool sameLongRange(const LongRangeBinding&a,const LongRangeBinding&b){
    return a.project==b.project&&a.asset==b.asset&&a.queue==b.queue&&a.owner==b.owner&&a.job==b.job&&
        a.catalog==b.catalog&&a.doc==b.doc&&a.preview==b.preview&&a.originPreview==b.originPreview&&
        a.manifest==b.manifest&&a.state==b.state&&a.ownerRow==b.ownerRow&&a.terminalJob==b.terminalJob&&
        a.cat==b.cat&&a.row==b.row&&a.descriptor==b.descriptor&&a.profile==b.profile&&a.index==b.index&&
        a.ranges==b.ranges&&a.selectedPlans==b.selectedPlans&&a.selectedIds==b.selectedIds;
}
QJsonObject readLongRange(Store&db,const LongRangeBinding&b,const std::function<bool()>&fresh){
    LongRangeChecks checks{"long_source.range_projection",true,{}};
    if(!checks.pass("fresh",fresh&&fresh()))return {};
    const auto digest=b.descriptor["sha256"].toString(),config=b.cat["configurationFingerprint"].toString();
    C::SourcePermit permit{b.asset,digest,config,b.profile,b.descriptor["bytes"].toInteger(),fresh};
    // Historical owner identifies the immutable evidence ledger; the live
    // scope here is a newly invoked local read, not the old owner's authority.
    const auto refs=C::currentReferences(db,{b.project,b.owner,b.doc["revision"].toInteger(),permit,b.ranges,fresh});
    if(!checks.pass("currentReferences",refs.size()==b.selectedIds.size()))return {};
    QSet<QString> rawRefs;
    for(qsizetype i=0;i<refs.size();++i){
        const auto &r=refs.at(i);const auto &plan=b.selectedPlans.at(i);
        if(!checks.pass("receiptIdentity",!(r.receiptId!=b.selectedIds.at(i)||r.observedRange.a!=plan["startMs"].toInteger()||
           r.observedRange.b!=plan["endMs"].toInteger()||r.coverage["processingStatus"]!="complete")))return {};
        const auto receipt=C::verifiedReceipt(db,r.receiptId,b.cat,plan);
        if(!checks.pass("immutableReceipt",!(receipt.isEmpty()||receipt["rawRef"]!=r.rawRef||receipt["chunkId"]!=r.chunkId||
           receipt["coverage"]!=r.coverage||rawRefs.contains(r.rawRef))))return {};
        rawRefs.insert(r.rawRef);
    }
    const auto scope=b.ranges.first().toObject();
    QHash<QString,QList<TimelineUnderstandingProjection::Interval>> ranges;
    ranges.insert(b.asset,{{scope["startMs"].toInteger(),scope["endMs"].toInteger()}});
    const auto freeze=UnderstandingProviderProjection::FrozenProjection::freeze(b.doc,b.project,b.owner,
        b.doc["revision"].toInteger(),{},ranges,UnderstandingProviderProjection::Access::SourceEvidence);
    const SourceUnderstanding::Grant grant{b.project,b.owner,b.asset,digest,b.profile,b.ranges,rawRefs,fresh};
    const QList<UnderstandingProviderProjection::QualifiedSource> proofs{{b.asset,ScopeEvidence::snapshotHash(b.row),digest,
        grant,[fresh,digest]{return fresh()?digest:QString{};}}};
    const auto p=freeze.compose(db,[&]{return db.get("documents",b.project);},fresh,proofs);
    const auto sources=p.payload["sources"].toArray();
    if(!checks.pass("projection",!(!p.current||p.payload["writeAuthority"]!=false||sources.size()!=1||!p.payload["clips"].toArray().isEmpty()||
       sources.first().toObject().value("sourceRanges")!=QJsonValue(b.ranges))))return {};
    const auto observation=sources.first().toObject()["observations"].toObject();
    if(!checks.pass("observation",!(observation["requestedRanges"]!=b.ranges||observation["scopeRestricted"]!=false||
       (observation["status"]!="observations_only"&&observation["status"]!="unknown")||
       observation["unsampledTime"]!="unknown"||!observation["speech"].toArray().isEmpty()||!fresh())))return {};
    return {{"state","ready"},{"writeAuthority",false},{"scope","selected_source_range_only"},
        {"audio","not_requested_in_original_recognition"},{"wholeSourceCoverage","not_asserted"},
        {"receiptCount",int(refs.size())},{"projection",p.payload}};
}
}
struct Studio::LongRangeRead {
    LongRangeBinding binding;
    ProposalSourceProof::HeldHash held;
    QJsonObject result;
};
void Studio::cancelLongSourceRange(){
    if(longRangeMonitor)longRangeMonitor->cancelled.store(true);
    longRangeRead.reset();longRangeMonitor.reset();longRangeAuthority={};
    longRangeStatus="cancelled";emit sourceRecognitionChanged();
}
QVariantMap Studio::longSourceRangeView()const{
    if(!longRangeEnabled()||!longSourceNativeUiEnabled())return {};
    if(!longRangeRead)return QVariantMap{{"state",longRangeStatus.isEmpty()?QString("idle"):longRangeStatus}};
    try{
        const auto &b=longRangeRead->binding;
        if(shuttingDown||!longRangeMonitor||longRangeMonitor->cancelled.load()||
           !longSourceNativeAuthorityCurrent(longRangeAuthority)||busy())return QVariantMap{{"state","stale"}};
        const auto span=b.ranges.first().toObject();
        const auto fresh=bindLongRange(const_cast<Store&>(db),b.project,b.asset,span["startMs"].toInteger(),
            span["endMs"].toInteger(),longRangeAuthority.route);
        if(!fresh||!sameLongRange(*fresh,b))return QVariantMap{{"state","stale"}};
        if(longRangeRead->result.isEmpty())return QVariantMap{{"state","reading"}};
        if(!ProposalSourceProof::nativeFileCurrent(longRangeRead->held.file,b.descriptor["path"].toString(),
            b.descriptor["objectStamp"].toString()))return QVariantMap{{"state","stale"}};
        // Retained result is only usable while its actual selected immutable
        // records still reconstruct; malformed/missing raw data cannot be
        // presented as a valid old result even if a pointer row survived.
        for(qsizetype i=0;i<b.selectedIds.size();++i)
            if(C::verifiedReceipt(db,b.selectedIds.at(i),b.cat,b.selectedPlans.at(i)).isEmpty())
                return QVariantMap{{"state","stale"}};
        return longRangeRead->result.toVariantMap();
    }catch(const std::exception&){return QVariantMap{{"state","stale"}};}
}
void Studio::queryLongSourceRange(const QString&assetId,qint64 startMs,qint64 endMs){
    if(longRangeMonitor)longRangeMonitor->cancelled.store(true);
    longRangeRead.reset();longRangeMonitor.reset();longRangeAuthority={};
    longRangeStatus="unavailable";
    if(!longRangeEnabled()||!longSourceNativeUiEnabled()||shuttingDown||busy()){emit sourceRecognitionChanged();return;}
    try{
        const auto pid=scope(),cid=activeConnectionId(),selected=chatModel(cid,false,pid);
        const LongNativeAuthority authority{pid,cid,selected,understandingRoute(db.get("connections",cid),selected),
            connectionConfig(cid),longSourceNativeAuthorityGeneration};
        const auto binding=bindLongRange(db,pid,assetId,startMs,endMs,authority.route,true);
        const bool authorityCurrent=longSourceNativeAuthorityCurrent(authority);
        Diagnostics::record("long_source.range_admission",{{"binding",bool(binding)},{"authority",authorityCurrent}});
        if(!binding||!authorityCurrent){emit sourceRecognitionChanged();return;}
        auto work=std::make_shared<LongRangeRead>();work->binding=*binding;
        auto monitor=std::make_shared<ProposalSourceProof::Monitor>();
        longRangeRead=work;longRangeMonitor=monitor;longRangeAuthority=authority;longRangeStatus="reading";
        emit sourceRecognitionChanged();
        auto *watch=new QFutureWatcher<ProposalSourceProof::HeldHash>(this);
        connect(watch,&QFutureWatcherBase::finished,this,[this,watch,work,monitor,authority,startMs,endMs]{
            watch->deleteLater();
            if(shuttingDown||longRangeRead!=work||longRangeMonitor!=monitor||monitor->cancelled.load())return;
            const auto deny=[&]{longRangeRead.reset();longRangeMonitor.reset();longRangeAuthority={};
                longRangeStatus="unavailable";emit sourceRecognitionChanged();};
            try{
                work->held=watch->result();const auto &b=work->binding;
                const auto fresh=[&]{
                    if(shuttingDown||!longRangeEnabled()||!longSourceNativeUiEnabled()||busy()||longRangeRead!=work||
                       longRangeMonitor!=monitor||monitor->cancelled.load()||!longSourceNativeAuthorityCurrent(authority)||
                       work->held.result["ok"]!=true||work->held.result["sha256"]!=b.descriptor["sha256"]||
                       work->held.result["bytes"]!=b.descriptor["bytes"]||
                       !ProposalSourceProof::nativeFileCurrent(work->held.file,b.descriptor["path"].toString(),
                           b.descriptor["objectStamp"].toString()))return false;
                    const auto current=bindLongRange(db,b.project,b.asset,startMs,endMs,authority.route);
                    return current&&sameLongRange(*current,b);
                };
                const bool heldCurrent=fresh();
                Diagnostics::record("long_source.range_held",{{"hashed",work->held.result["ok"]==true},{"current",heldCurrent}});
                if(!heldCurrent){deny();return;}
                work->result=readLongRange(db,b,fresh);
                const bool resultCurrent=fresh();
                Diagnostics::record("long_source.range_return",{{"result",!work->result.isEmpty()},{"current",resultCurrent}});
                if(work->result.isEmpty()||!resultCurrent){deny();return;}
                longRangeStatus="ready";emit sourceRecognitionChanged();
            }catch(const std::exception&){deny();}
        });
        watch->setFuture(QtConcurrent::run([descriptor=binding->descriptor,monitor]{
            return ProposalSourceProof::hashHeld(descriptor,monitor,C::maxSourceBytes);
        }));
    }catch(const std::exception&){longRangeStatus="unavailable";emit sourceRecognitionChanged();}
}
