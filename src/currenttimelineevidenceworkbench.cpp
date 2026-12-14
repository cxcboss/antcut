#include "studio.h"
#include "currenttimelineevidence.h"
#include "sourceunderstandingplanproof.h"
#include "projectroute.h"
#include "turnexecutioncontract.h"
#include <QFutureWatcher>
#include <QtConcurrent>
#include "core/sourceprofileprobe.h"
#include "media/audiotiming.h"
#include "media/sourceaudiocache.h"
#include <QElapsedTimer>
#include <QFileInfo>
#include <QDir>
#include <QStandardPaths>
#include <QSysInfo>
namespace E=CurrentTimelineEvidence;
namespace C=SourceUnderstandingCatalog;
namespace S=SourceUnderstandingPlanProof;
namespace R=RecognizedMaterialRead;
namespace H=RecognizedMaterialReadHost;
namespace {
struct ReadRuntime {
    ProposalSourceProof::HeldHash held;
    QString helper,probe,visual,helperStamp,probeStamp,visualStamp,audioStamp;
    QJsonObject profile;
};
QString readVisualDecoder(const QString&helper){
#ifdef Q_OS_WIN
    const QDir bin=QFileInfo(helper).absoluteDir();
    for(const auto&file:{bin.filePath("Helpers/ffmpeg.exe"),bin.filePath("ffmpeg.exe")})
        if(QFileInfo(file).isFile())return QFileInfo(file).canonicalFilePath();
    return QFileInfo(QStandardPaths::findExecutable("ffmpeg")).canonicalFilePath();
#else
    Q_UNUSED(helper);return {};
#endif
}
bool readRuntimeCurrent(const ReadRuntime&r){
    return !r.helperStamp.isEmpty()&&!r.probeStamp.isEmpty()&&
        SourceAudioCache::strongFileStamp(r.helper)==r.helperStamp&&SourceAudioCache::strongFileStamp(r.probe)==r.probeStamp&&
        (r.visual.isEmpty()||(!r.visualStamp.isEmpty()&&SourceAudioCache::strongFileStamp(r.visual)==r.visualStamp))&&
        (r.audioStamp.isEmpty()||AudioTiming::sourceEvidenceRuntimeStamp()==r.audioStamp);
}
ReadRuntime qualifyRead(const QJsonObject&descriptor,const QJsonObject&profile,const QJsonObject&route,
                        const QString&helper,const QString&probe,const std::shared_ptr<ProposalSourceProof::Monitor>&monitor,qint64 duration,bool ordinary){
    ReadRuntime out;
    const auto cancelled=[&]{return monitor->cancelled.load();};
    if(cancelled())return {};
    const auto path=descriptor["path"].toString(),digest=descriptor["sha256"].toString(),stamp=descriptor["objectStamp"].toString();
    out.held=ProposalSourceProof::hashHeld(descriptor,monitor,C::maxSourceBytes);
    const auto current=[&]{return !cancelled()&&out.held.result["ok"]==true&&out.held.result["sha256"]==digest&&out.held.file&&
        ProposalSourceProof::nativeFileCurrent(out.held.file,path,stamp);};
    if(!current())return {};
    out.helper=helper;out.probe=probe;out.visual=readVisualDecoder(helper);
#ifdef Q_OS_WIN
    if(out.visual.isEmpty())return {};
#endif
    out.helperStamp=SourceAudioCache::strongFileStamp(helper);out.probeStamp=SourceAudioCache::strongFileStamp(probe);
    if(!out.visual.isEmpty())out.visualStamp=SourceAudioCache::strongFileStamp(out.visual);
    const auto helperDigest=SourceAudioCache::stableRuntimeDigest(helper,cancelled),probeDigest=SourceAudioCache::stableRuntimeDigest(probe,cancelled);
    const auto visualDigest=out.visual.isEmpty()?QString{}:SourceAudioCache::stableRuntimeDigest(out.visual,cancelled);
    if(helperDigest.isEmpty()||probeDigest.isEmpty()||(!out.visual.isEmpty()&&visualDigest.isEmpty())||!current())return {};
    SourceProfileProbe::Options opt;opt.ffprobe=probe;opt.ffprobeSha256=probeDigest;opt.sourceSha256=digest;opt.current=current;opt.cancelled=cancelled;
    auto report=SourceProfileProbe::inspect(path,opt);
    QList<QJsonObject> videos,audios;
    for(auto v:report["streams"].toArray()){
        const auto row=v.toObject();
        if(row["type"]=="video")videos.append(row);else if(row["type"]=="audio")audios.append(row);
    }
    if(report["status"]!="metadata_observed"||videos.size()!=1||audios.size()>1||videos.first()["attachedPicture"]!=false||
       report["formatOriginMicros"]!=0||!report["formatDurationMicros"].isDouble()||
       qAbs(report["formatDurationMicros"].toInteger()-duration*1000)>1000||videos.first()["startPtsMicrosFloor"]!=0||
       (!audios.isEmpty()&&audios.first()["startPtsMicrosFloor"]!=0))return {};
    using SM=SourceProfileProbe::SelectionMode;
    report=SourceProfileProbe::select(report,{SM::AbsoluteIndex,videos.first()["index"].toInt(-1)},
        audios.isEmpty()?SourceProfileProbe::Selection{SM::NoStream,-1}:SourceProfileProbe::Selection{SM::AbsoluteIndex,audios.first()["index"].toInt(-1)});
    QList<QJsonObject> runtimes;
    if(audios.isEmpty())runtimes.append(QJsonObject{{"status","no_audio_track"},{"pipeline","not_run"}});
    else{
        // No speech inference. A historic explicit unavailable profile may
        // support visual observations only; its missing speech remains unknown.
        out.audioStamp=AudioTiming::sourceEvidenceRuntimeStamp();
        // Ordinary recognition can produce exactly the same pinned
        // runtime without cache I/O. Requalify its identity only; do not
        // transcribe, consult the cache, or turn on any feature switch.
        if(ordinary||AudioTiming::sourceEvidenceCacheEnabled()){
            const auto runtime=AudioTiming::sourceEvidenceRuntimeIdentity(cancelled);
            if(!runtime.isEmpty())runtimes.append(runtime);
        }
        runtimes.append(QJsonObject{{"status","unavailable"},{"pipeline","attempted_unavailable"}});
        runtimes.append(QJsonObject{{"status","unavailable"},{"pipeline","not_run"}});
    }
    for(const auto&runtime:runtimes){
        const auto files=runtime["files"].toObject();
        const auto decoder=C::hash({{"helper",helperDigest},{"platform",QSysInfo::kernelType()},{"os",QSysInfo::productVersion()},
            {"architecture",QSysInfo::currentCpuArchitecture()},{"probe",probeDigest},{"audioDecoder",files.value("decoder")},
            {"visualDecoder",visualDigest.isEmpty()?QJsonValue("native_AVFoundation"):QJsonValue(visualDigest)}});
        const QJsonObject pins{{"decoderFingerprint",decoder},{"samplingFingerprint",profile["samplingFingerprint"]},
            {"visualFingerprint",C::hash({{"version",1},{"route",route},{"helper",helperDigest}})},
            {"asrFingerprint",C::hash(runtime)},{"asrParamsFingerprint",C::hash({{"pipeline",runtime.value("pipeline")},{"factVersion",runtime.value("factVersion")}})},
            {"diarizerFingerprint",C::hash({{"speaker",files.value("speaker")},{"segmentation",files.value("segmentation")},
                {"embedding",files.value("embedding")},{"available",runtime.value("diarizerAvailable")},{"status",runtime.value("status")}})},
            {"resampleFingerprint",C::hash({{"pipeline",runtime.value("pipeline")},{"decoder",files.value("decoder")}})}};
        const auto candidate=SourceProfileProbe::profile(report,digest,pins);
        if(candidate==profile&&SourceUnderstanding::profileValid(candidate)){out.profile=candidate;break;}
    }
    if(out.profile.isEmpty()||!current()||!readRuntimeCurrent(out))return {};
    return out;
}
}

void Studio::beginCurrentTimelineEvidence(QJsonObject j){
    if(j.contains("recognizedMaterialReadAtSend")||db.get("chat/"+j.value("projectId").toString(),j.value("messageId").toString()).contains("recognizedMaterialReadAtSend")){beginRecognizedMaterialRead(std::move(j));return;}
    const auto id=j.value("id").toString(),pid=j.value("projectId").toString(),mid=j.value("messageId").toString();
    const auto epoch=epochs.value(id);const auto owner=db.get("chat/"+pid,mid),doc=db.get("documents",pid);
    const auto cert=j.value("currentTimelineEvidenceAtSend").toObject();
    const auto prompt=j.value("prompt").toString();
    const auto selected=owner.value("selectedClipId").toString();
    QStringList ids;for(auto v:owner.value("selectedClipIds").toArray())ids.append(v.toString());
    if(ids.isEmpty()&&!selected.isEmpty())ids.append(selected);
    const auto b=E::bind(doc,ids,E::parse(prompt));
    const auto valid=[&]{
        return b&&!cert.isEmpty()&&E::enabled()&&j.value("stage")=="current_timeline_evidence"&&
            cert==E::certificate(doc,mid,prompt,ids)&&owner.value("currentTimelineEvidenceAtSend")==cert&&
            owner.value("text")==prompt&&owner.value("status")=="running"&&owner.value("role")=="user"&&
            scope()==pid&&current.value("id")==pid&&!db.get("paused",pid).value("value").toBool()&&ProjectRoute::jobValid(db,j)&&
            j.value("commands").toArray().isEmpty()&&!db.hasRoundEdits(pid,id)&&
            QStringList{"read","source_read"}.contains(j.value("turnExecutionContract").toObject().value("kind").toString())&&
            TurnExecutionContract::identity(j.value("turnExecutionContract").toObject(),j,owner);
    };
    if(!valid()){completeDialogue(j,"请重新指定当前片段和时间。",true);return;}
    // Old evidence queries may not search earlier all-imported turns once
    // a selected pointer owns this project, even if the latter is stale.
    if(C::selectedProjectPointer(db,pid)){completeDialogue(j,"请核对本批识别范围。",true);return;}
    if(j.value("currentTimelineEvidenceAttempted").toBool()){
        if(currentTimelineEvidenceMonitors.contains(id))return;
        completeDialogue(j,"核对已中断，请重新发起。",true);return;
    }
    const auto row=C::assetRow(doc,b->asset);const auto path=row.value("path").toString(),digest=row.value("contentId").toString();
    const auto stamp=ProposalSourceProof::nativeFileStamp(path),signature=analysisFileSignature(path);
    const auto bytes=QFileInfo(path).size();
    if(!C::fingerprint(digest)||stamp.isEmpty()||signature.isEmpty()||bytes<=0||bytes>C::maxSourceBytes){
        completeDialogue(j,"原片待重新核对。",true);return;
    }
    const QJsonObject descriptor{{"path",path},{"sha256",digest},{"signature",signature},{"objectStamp",stamp},{"bytes",bytes}};
    auto monitor=std::make_shared<ProposalSourceProof::Monitor>();
    currentTimelineEvidenceMonitors[id]=monitor;
    j["currentTimelineEvidenceAttempted"]=true;updateJob(j);
    if(!activeJobs.contains(id)||epochs.value(id)!=epoch||C::selectedProjectPointer(db,pid)){
        currentTimelineEvidenceMonitors.remove(id);
        if(activeJobs.contains(id)&&epochs.value(id)==epoch)completeDialogue(j,"请核对本批识别范围。",true);
        return;
    }
    auto *watch=new QFutureWatcher<ProposalSourceProof::HeldHash>(this);
    connect(watch,&QFutureWatcherBase::finished,this,[this,watch,id,pid,mid,epoch,doc,cert,descriptor,monitor,b=*b,row,prompt]{
        watch->deleteLater();
        if(currentTimelineEvidenceMonitors.value(id)!=monitor)return;
        currentTimelineEvidenceMonitors.remove(id);
        if(shuttingDown||!activeJobs.contains(id)||epochs.value(id)!=epoch||monitor->cancelled.load())return;
        auto live=db.get("jobs",id);
        try {
        const auto held=watch->result();
        const auto active=[&]{
            const auto latest=db.get("jobs",id),actual=db.get("documents",pid),o=db.get("chat/"+pid,mid);
            return !monitor->cancelled.load()&&!shuttingDown&&epochs.value(id)==epoch&&activeJobs.contains(id)&&
                !C::selectedProjectPointer(db,pid)&&!db.get("paused",pid).value("value").toBool()&&
                scope()==pid&&current.value("id")==pid&&latest.value("status")=="running"&&
                latest.value("stage")=="current_timeline_evidence"&&latest.value("commands").toArray().isEmpty()&&
                latest.value("currentTimelineEvidenceAtSend")==cert&&o.value("currentTimelineEvidenceAtSend")==cert&&
                o.value("status")=="running"&&o.value("text")==prompt&&
                ProjectRoute::jobValid(db,latest)&&!db.hasRoundEdits(pid,id)&&
                ScopeEvidence::snapshotHash(actual)==ScopeEvidence::snapshotHash(doc)&&
                held.result.value("ok")==true&&held.result.value("sha256")==descriptor.value("sha256")&&
                held.result.value("objectStamp")==descriptor.value("objectStamp")&&held.file&&
                ProposalSourceProof::nativeFileCurrent(held.file,descriptor.value("path").toString(),descriptor.value("objectStamp").toString());
        };
        const auto unknown=[&](QString reason){if(activeJobs.contains(id)&&db.get("jobs",id).value("status")=="running")completeDialogue(live,reason,true);};
        if(!active()){unknown("原片或草稿已变化。");return;}
        // Resolve only the authorized asset from prior actual queue receipts.
        // Do not fetch other source records or give the cache write authority.
        QJsonObject binding;QSet<QString> seen;int visited=0;bool ambiguous=false;
        db.visitNewest("chat/"+pid,[&](const QString&,const QJsonObject&m){
            if(++visited>128)return false;
            const auto key=m.value("sourceUnderstandingQueue").toString();
            if(m.value("role")!="user"||!C::fingerprint(key)||seen.contains(key))return true;
            seen.insert(key);
            const auto manifest=C::manifest(db,key),state=C::state(db,key),consent=manifest.value("consent").toObject();
            const auto asset=C::descriptor(manifest,b.asset),item=C::item(state,b.asset);
            // Selected evidence needs its stricter terminal proof through the
            // typed read path; never borrow incomplete/cancelled scope here.
            if(manifest.value("project")!=pid||!C::consentValid(consent)||m.value("sourceUnderstandingConsent")!=consent||
                consent.value("mode")!="all_imported"||C::selectedOwnerReserved(db,m.value("id").toString(),m)||
                asset.value("rowHash")!=C::hash(row)||item.value("digest")!=descriptor.value("sha256")||
                !QStringList{"complete","partial"}.contains(item.value("state").toString()))return true;
            // First pilot is restricted to the existing single completed chunk,
            // matching the B3 source receipt verifier. No partial stale pointer.
            const auto chunks=item.value("chunks").toArray();const auto catalog=item.value("catalogKey").toString();
            if(chunks.size()!=1)return true;
            const auto cat=db.get(C::catalogSpace,catalog);const auto pointers=cat.value("pointers").toArray();
            if(pointers.size()!=1)return true;
            const auto rid=pointers.first().toObject().value("receiptId").toString();
            const auto producer=db.get(C::receiptSpace,rid).value("owner").toString();
            if(C::selectedOwnerReserved(db,producer,C::ownerRow(db,pid,producer)))return true;
            const auto receipt=C::verifiedReceipt(db,rid,cat);
            if(chunks.first().toObject().value("receiptId")!=rid||receipt.isEmpty())return true;
            const QJsonArray full{C::span({0,row.value("durationMs").toInteger(-1)})};
            const QJsonObject candidate{{"rowHash",C::hash(row)},{"catalog",catalog},{"receipt",rid},{"digest",item.value("digest")},
                {"profile",item.value("profile")},{"config",consent.value("configurationFingerprint")},
                {"rawRef",receipt.value("rawRef")},{"chunk",receipt.value("chunkId")},{"ranges",full}};
            if(!S::receiptCurrent(db,pid,b.asset,row,candidate,{{"ranges",full}}))return true;
            if(!binding.isEmpty()&&binding!=candidate){ambiguous=true;return false;}
            binding=candidate;return true;
        });
        if(ambiguous||visited>128||binding.isEmpty()||!active()){unknown("当前原片证据不足，请先识别。");return;}
        const auto fresh=[&]{return active()&&S::receiptCurrent(db,pid,b.asset,row,binding,{{"ranges",binding.value("ranges")}});};
        const auto digest=binding.value("digest").toString();const auto profile=binding.value("profile").toObject();
        const QJsonArray allowed{E::T::json(b.source)};
        C::SourcePermit permit{b.asset,digest,binding.value("config").toString(),profile,descriptor.value("bytes").toInteger(),fresh};
        const auto refs=C::currentReferences(db,{pid,mid,doc.value("revision").toInteger(-1),permit,allowed,active});
        if(refs.size()!=1||refs.first().receiptId!=binding.value("receipt").toString()){unknown("当前区间没有核实证据。");return;}
        SourceUnderstanding::Grant grant{pid,mid,b.asset,digest,profile,allowed,{refs.first().rawRef},fresh};
        E::P::QualifiedSource proof{b.asset,ScopeEvidence::snapshotHash(row),digest,grant,[&]{return fresh()?digest:QString{};}};
        QHash<QString,QList<E::T::Interval>> ranges;ranges.insert(b.asset,{b.source});
        const auto projection=E::P::FrozenProjection::freeze(doc,pid,mid,doc.value("revision").toInteger(),{b.clip},ranges,E::P::Access::SourceEvidence)
            .compose(db,[&]{return db.get("documents",pid);},active,{proof});
        const auto text=E::answer(projection,b);
        if(text.isEmpty()||!fresh()){unknown("当前区间没有足够证据。");return;}
        live["dialogueVerified"]=true;live["readEvidenceHostAnswer"]=true;
        completeDialogue(live,text,false);
        } catch(const std::exception&) {
            if(activeJobs.contains(id)&&db.get("jobs",id).value("status")=="running")failJob(id,"原片证据待核对。");
        }
    });
    watch->setFuture(QtConcurrent::run([descriptor,monitor]{return ProposalSourceProof::hashHeld(descriptor,monitor,C::maxSourceBytes);}));
}

void Studio::beginRecognizedMaterialRead(QJsonObject j){
    const auto id=j["id"].toString(),pid=j["projectId"].toString(),mid=j["messageId"].toString(),prompt=j["prompt"].toString();
    const auto epoch=epochs.value(id);const auto owner=db.get("chat/"+pid,mid),doc=db.get("documents",pid),cert=j["recognizedMaterialReadAtSend"].toObject();
    const auto req=H::parse(prompt);QStringList selected;
    const auto admission=currentTimelineEvidenceMonitors.value(id);
    const bool ordinary=H::ordinaryMarked(db,j,owner)||(admission&&!admission->ownerAdmissionHash.isEmpty());
    const auto batch=j[H::ordinaryKey].toString();
    const auto reject=[&](const QString&reason){
        if(ordinary&&admission&&currentTimelineEvidenceMonitors.value(id)==admission){
            admission->cancelled.store(true);currentTimelineEvidenceMonitors.remove(id);
        }
        if(activeJobs.contains(id)&&epochs.value(id)==epoch&&db.get("jobs",id)["status"]=="running")
            completeDialogue(j,reason,true);
    };
    for(auto v:owner["selectedClipIds"].toArray())selected.append(v.toString());
    if(selected.isEmpty()&&!owner["selectedClipId"].toString().isEmpty())selected.append(owner["selectedClipId"].toString());
    const auto baseCurrent=[this,id,pid,mid,epoch,doc,cert,prompt,selected,ordinary,admission,req]{
        const auto job=db.get("jobs",id),owner=db.get("chat/"+pid,mid),actual=db.get("documents",pid);
        const auto turn=job["turnExecutionContract"].toObject();
        const bool enabled=ordinary?
            admission&&!admission->cancelled.load()&&currentTimelineEvidenceMonitors.value(id)==admission&&
            admission->ownerProject==pid&&H::ordinaryBound(db,job,owner,admission->ownerAdmissionHash)&&
            (req.bin||[&]{
                auto now=clipSelection;if(now.isEmpty()&&!selection.isEmpty())now.append(selection);
                return now==selected;
            }()):H::enabled();
        return enabled&&!shuttingDown&&activeJobs.contains(id)&&epochs.value(id)==epoch&&scope()==pid&&current["id"]==pid&&
            !db.get("paused",pid).value("value").toBool()&&
            actual==doc&&owner["role"]=="user"&&owner["text"]==prompt&&owner["status"]=="running"&&
            [&]{QStringList ids;for(auto v:owner["selectedClipIds"].toArray())ids.append(v.toString());
                if(ids.isEmpty()&&!owner["selectedClipId"].toString().isEmpty())ids.append(owner["selectedClipId"].toString());return ids==selected;}()&&
            job["status"]=="running"&&job["stage"]=="current_timeline_evidence"&&job["prompt"]==prompt&&
            !cert.isEmpty()&&cert==H::certificate(doc,mid,prompt,selected)&&owner["recognizedMaterialReadAtSend"]==cert&&
            job["recognizedMaterialReadAtSend"]==cert&&job["currentTimelineEvidenceAtSend"]==cert&&
            ProjectRoute::jobValid(db,job)&&TurnExecutionContract::identity(turn,job,owner)&&TurnExecutionContract::documentCurrent(turn,actual)&&
            QStringList{"read","source_read"}.contains(turn["kind"].toString())&&job["commands"].toArray().isEmpty()&&
            job["wantsExport"]==false&&job["requiresTimelineEdit"]==false&&!db.hasRoundEdits(pid,id);
    };
    if(!baseCurrent()){reject("请重新指定素材和时间。");return;}
    if(j["currentTimelineEvidenceAttempted"]==true){
        if(currentTimelineEvidenceMonitors.contains(id))return;
        reject("核对已中断，请重新发起。");return;
    }
    const auto aid=cert["asset"].toString();const auto row=C::assetRow(doc,aid);
    const auto digest=row["contentId"].toString(),path=row["path"].toString();
    const auto pointer=db.get("sourceRecognitionManager/v1/project",pid);const auto queue=pointer["queue"].toString();
    const auto manifest=C::manifest(db,queue),state=C::state(db,queue),item=C::item(state,aid);
    const auto consent=manifest["consent"].toObject(),profile=item["profile"].toObject();
    const auto old=C::ownerRow(db,pid,state["activeOwner"].toString()),route=S::recognitionRoute(db.get("connections",old["connectionId"].toString()),old["requestedModel"].toString());
    const bool scoped=C::selectedQueueReserved(db,pid,queue);
    const auto scopeProof=scoped?R::selectedReadEvidence(db,pid,queue,manifest,state,row,ordinary):QJsonObject{};
    if(pointer["project"]!=pid||manifest["project"]!=pid||route.isEmpty()||C::hash(route)!=consent["configurationFingerprint"]||
       !SourceUnderstanding::profileValid(profile)||!C::fingerprint(digest)||C::descriptor(manifest,aid)["rowHash"]!=C::hash(row)||
       item["digest"]!=digest||!QStringList{"complete","partial"}.contains(item["state"].toString())||
       (scoped&&scopeProof.isEmpty())||(ordinary&&(!scoped||scopeProof["batch"]!=batch))||
       (!ordinary&&R::ordinaryOriginMarked(db,pid,queue))){
        reject("当前素材证据不足。");return;
    }
    if(ordinary&&req.modality==R::Modality::Speech&&
       db.get(C::receiptSpace,scopeProof["receipt"].toString())["coverage"].toObject()["audio"].toObject()["asrStatus"]!="estimated_cues"){
        reject("当前区间原话未知。");return;
    }
    const auto scopeCurrent=[this,pid,queue,pointer,scoped,state,ordinary,row,scopeProof]{
        if(db.get("sourceRecognitionManager/v1/project",pid)!=pointer)return false;
        if(scoped&&db.get(C::queueSpace,queue)!=state)return false;
        return !ordinary||R::selectedReadEvidence(db,pid,queue,C::manifest(db,queue),state,row,true)==scopeProof;
    };
    if(ordinary&&(!baseCurrent()||!scopeCurrent())){reject("本批素材范围已变化。");return;}
    if(scoped&&!R::selectedReadFileCurrent(path,scopeProof["file"].toObject())){
        reject("原片已变化，请重新识别。");return;
    }
    const auto stamp=ProposalSourceProof::nativeFileStamp(path),signature=analysisFileSignature(path),helper=QFileInfo(helperPath()).canonicalFilePath(),probe=QFileInfo(AudioTiming::executable("ffprobe")).canonicalFilePath();
    const qint64 bytes=QFileInfo(path).size();
    if(bytes<=0||bytes>C::maxSourceBytes||stamp.isEmpty()||signature.isEmpty()||helper.isEmpty()||probe.isEmpty()){
        reject("原片或识别组件待核对。");return;
    }
    const QJsonObject descriptor{{"path",path},{"sha256",digest},{"signature",signature},{"objectStamp",stamp},{"bytes",bytes}};
    auto monitor=ordinary?admission:std::make_shared<ProposalSourceProof::Monitor>();
    currentTimelineEvidenceMonitors[id]=monitor;j["currentTimelineEvidenceAttempted"]=true;updateJob(j);
    if(!baseCurrent()||!scopeCurrent()||(scoped&&
       R::selectedReadEvidence(db,pid,queue,C::manifest(db,queue),C::state(db,queue),row,ordinary)!=scopeProof)){
        if(!ordinary)currentTimelineEvidenceMonitors.remove(id);
        reject("请核对本批识别范围。");return;
    }
    auto* watch=new QFutureWatcher<ReadRuntime>(this);
    connect(watch,&QFutureWatcherBase::finished,this,[this,watch,id,pid,mid,epoch,doc,cert,req,aid,descriptor,monitor,baseCurrent,profile,consent,queue,route,scopeCurrent,ordinary,batch]{
        watch->deleteLater();
        if(currentTimelineEvidenceMonitors.value(id)!=monitor)return;
        const auto stop=[&](const QString&reason){
            currentTimelineEvidenceMonitors.remove(id);
            if(!shuttingDown&&activeJobs.contains(id)&&epochs.value(id)==epoch&&db.get("jobs",id)["status"]=="running")
                completeDialogue(db.get("jobs",id),reason,true);
        };
        try{
            const auto runtime=watch->result();
            const auto fresh=[this,id,pid,epoch,queue,monitor,baseCurrent,runtime,descriptor,route,scopeCurrent]{
                return !monitor->cancelled.load()&&currentTimelineEvidenceMonitors.value(id)==monitor&&baseCurrent()&&scopeCurrent()&&
                    !runtime.profile.isEmpty()&&runtime.held.file&&QFileInfo(helperPath()).canonicalFilePath()==runtime.helper&&QFileInfo(AudioTiming::executable("ffprobe")).canonicalFilePath()==runtime.probe&&
                    readVisualDecoder(runtime.helper)==runtime.visual&&
                    ProposalSourceProof::nativeFileCurrent(runtime.held.file,descriptor["path"].toString(),descriptor["objectStamp"].toString())&&
                    readRuntimeCurrent(runtime)&&db.get("sourceRecognitionManager/v1/project",pid)["queue"]==queue&&
                    [&]{const auto state=C::state(db,queue),old=C::ownerRow(db,pid,state["activeOwner"].toString());
                        return S::recognitionRoute(db.get("connections",old["connectionId"].toString()),old["requestedModel"].toString())==route;}();
            };
            if(!fresh()){stop("原片或识别配置待核对。");return;}
            R::Permit p;p.project=pid;p.owner=mid;p.asset=aid;p.revision=doc["revision"].toInteger(-1);p.document=doc;p.certificate=cert;
            p.ranges=cert["ranges"].toArray();p.modality=req.modality;p.occurrence=cert["mapping"].toObject()["clip"].toString();
            if(!req.bin)p.timeline=req.range;
            if(ordinary)p.ordinaryBatch=batch;
            p.current=fresh;p.source={aid,descriptor["sha256"].toString(),consent["configurationFingerprint"].toString(),profile,descriptor["bytes"].toInteger(),fresh};
            QElapsedTimer timer;timer.start();
            QJsonObject sealed;R::QueryStats stats;const auto projection=R::query(db,p,&sealed,&stats);
            const auto ms=timer.elapsed();
            if(sealed.isEmpty()||projection["status"]=="unavailable"){stop("当前区间没有核实证据。");return;}
            const auto response=H::answer(projection);
            if(response.isEmpty()){stop("当前区间内容未知。");return;}
            // Hash selected actual bytes again on a worker. Maintain the
            // first held object through the projection and second proof.
            auto* finish=new QFutureWatcher<ProposalSourceProof::HeldHash>(this);
            connect(finish,&QFutureWatcherBase::finished,this,[this,finish,id,pid,mid,epoch,monitor,p,sealed,response,descriptor,ms,stats,ordinary]{
                finish->deleteLater();
                if(currentTimelineEvidenceMonitors.value(id)!=monitor)return;
                if(shuttingDown||!activeJobs.contains(id)||epochs.value(id)!=epoch){currentTimelineEvidenceMonitors.remove(id);return;}
                auto live=db.get("jobs",id);
                if(monitor->cancelled.load()){
                    currentTimelineEvidenceMonitors.remove(id);
                    if(ordinary&&live["status"]=="running")completeDialogue(live,"本批素材范围已变化。",true);
                    return;
                }
                try{
                    const auto held=finish->result();QElapsedTimer recheck;recheck.start();
                    const bool valid=held.result["ok"]==true&&held.result["sha256"]==descriptor["sha256"]&&held.file&&
                        ProposalSourceProof::nativeFileCurrent(held.file,descriptor["path"].toString(),descriptor["objectStamp"].toString())&&
                        p.current()&&R::snapshot(db,p)==sealed;
                    const auto recheckMs=recheck.elapsed();
                    if(!ordinary||!valid||live["status"]!="running")currentTimelineEvidenceMonitors.remove(id);
                    if(live["status"]!="running")return;
                    if(!valid){completeDialogue(live,"原片或识别证据已变化。",true);return;}
                    live["recognizedMaterialReadStats"]=QJsonObject{{"receiptCount",sealed["selected"].toArray().size()},{"projectionMs",ms},{"recheckMs",recheckMs},
                        {"sourceBytesHashed",monitor->bytesRead.load()},{"fullSnapshots",stats.fullSnapshots+1},{"cheapFreshnessChecks",stats.cheapChecks}};
                    live["dialogueVerified"]=true;live["readEvidenceHostAnswer"]=true;
                    completeDialogue(live,response,false);
                }catch(const std::exception&){
                    currentTimelineEvidenceMonitors.remove(id);
                    if(live["status"]=="running")completeDialogue(live,"素材证据待核对。",true);
                }
            });
            finish->setFuture(QtConcurrent::run([descriptor,monitor]{return ProposalSourceProof::hashHeld(descriptor,monitor,C::maxSourceBytes);}));
        }catch(const std::exception&){stop("素材证据待核对。");}
    });
    const qint64 duration=row["durationMs"].toInteger();
    watch->setFuture(QtConcurrent::run([descriptor,profile,route,helper,probe,monitor,duration,ordinary]{
        return qualifyRead(descriptor,profile,route,helper,probe,monitor,duration,ordinary);
    }));
}
