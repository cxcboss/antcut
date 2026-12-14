#include "studio.h"
#include "common.h"
#include "sourceunderstandingrecognitionview.h"
#include "core/analysisinput.h"
#include "core/diagnostics.h"
#include "media/sourceaudiocache.h"
#include "sourceunderstandingplanproof.h"
#include <QDir>
#include <QFutureWatcher>
#include <QFileInfo>
#include <QFile>
#include "media/sourcenativepcmclock.h"
#include "core/sourceunderstandingtimedtext.h"
#include "media/audiotiming.h"
#include "core/sourceprofileprobe.h"
#include <utility>
#include <QUrl>
#include <QtConcurrent>

namespace SourceRecognitionView {
namespace {
bool eligible(const QJsonObject&a){
    const auto duration=a.value("durationMs").toInteger(-1);
    return Edit::isImportedAsset(a)&&((a.value("kind")=="video"&&duration>0&&duration<=600000)||
        (qEnvironmentVariableIntValue("ANTCUT_SOURCE_UNDERSTANDING_LOCAL_KINDS_ENABLE")==1&&
            !C::localKindFor(a.value("kind").toString()).isEmpty()));
}
bool selectedEligible(const QJsonObject&row,bool ordinary=false){
    if((!ordinary&&!eligible(row))||!C::fingerprint(row.value("contentId").toString()))return false;
    const auto path=row.value("path").toString(),kind=row.value("kind").toString();
    if(!QFileInfo(path).isAbsolute())return false;
    const auto suffix=QFileInfo(path).suffix().toLower();
    return kind=="video"||(kind=="audio"&&suffix=="wav")||(kind=="subtitle"&&suffix=="srt");
}
Queue load(Store&db,const QString&project,const QString&key){
    Queue q;const auto m=C::manifest(db,key),s=C::state(db,key);
    if(m.value("project")!=project||s.isEmpty())return q;
    const auto mid=s.value("activeOwner").toString();const auto owner=db.get("chat/"+project,mid);
    if(owner.contains("longSourceNativeVersion")||!db.get("longSourceRecognition/v1/original",key).isEmpty()||owner.value("role")!="user"||owner.value("analysisOnly")!=true||
       owner.value("sourceUnderstandingQueue")!=key||owner.value("sourceUnderstandingConsent")!=m.value("consent"))
        return q;
    q.key=key;q.manifest=m;q.state=s;q.owner=owner;
    // A terminal queue can retain runAllowed. Native owner and job lifecycle
    // control visible activity, never the cached flag alone.
    for(auto v:db.jobsForMessages({mid})){
        const auto head=v.toObject();
        if(head.value("projectId")!=project||head.value("messageId")!=mid)continue;
        const auto job=db.get("jobs",head.value("id").toString());
        if(job.value("sourceUnderstandingQueue")!=key||job.value("analysisOnly")!=true)continue;
        if(!q.job.isEmpty())return {};
        q.job=job;
    }
    if(m.contains("selectedImportedHash")||C::selectedOwnerReserved(db,mid,owner)){
        if(!C::selectedConsent(m.value("consent").toObject())||!C::selectedJobBound(db,q.job)||
           s.value("items").toObject().keys()!=m.value("assets").toObject().keys()||
           (q.job.value("status")=="completed"&&
                (owner.value("status")!="done"||!C::selectedCompletionCurrent(db,q.job,s))))return {};
    }
    q.active=s.value("runAllowed")==true&&
        (QStringList{"running","queued","pending"}.contains(q.job.value("status").toString())||
         QStringList{"pending","queued","running"}.contains(owner.value("status").toString()));
    return q;
}
QJsonObject recordedCoverage(Store&db,const QJsonObject&m,const QString&aid,const QJsonObject&item){
    // Small stored counters only. No raw observation decoding or filesystem
    // probe from a view refresh. This is recorded processing history, not
    // a new assertion of current source bytes or semantic truth.
    if(item.contains("localPlan")){
        const auto rid=item.value("localReceiptId").toString(),key=item.value("localCatalogKey").toString();
        const auto receipt=db.get(C::localReceiptSpace,rid),cat=db.get(C::localCatalogSpace,key);
        const auto binding=receipt.value("binding").toObject(),plan=item.value("localPlan").toObject();
        if(!C::fingerprint(rid)||C::hash(receipt)!=rid||cat.value("currentReceiptId")!=rid||
            !C::localPlanScopeMatches(plan,m.value("consent").toObject())||
            binding.value("asset")!=aid||binding.value("project")!=m.value("project")||
            binding.value("rowHash")!=C::descriptor(m,aid).value("rowHash")||binding.value("plan")!=plan||
            receipt.value("status")!=item.value("state")||
            cat.value("identity")!=C::localIdentity(m.value("project").toString(),aid,binding.value("rowHash").toString(),plan))return {};
        const bool audio48=receipt.value("modality")=="audio_wav48";
        const bool audio=C::isLocalAudio(receipt.value("modality").toString());
        if(plan.value("kind")!=receipt.value("modality")||(!audio&&receipt.value("modality")!="subtitle_srt"))return {};
        const auto producerId=receipt.value("producerReceiptId").toString();
        const auto producer=db.get(audio48?"sourceUnderstandingCanonicalAudio/v2/wav48Receipts":
            audio?"sourceUnderstandingCanonicalAudio/v1/receipts":"authoredTimedText/v1/receipts",producerId);
        if(!C::fingerprint(producerId)||C::hash(producer)!=producerId)return {};
        if(audio48){
            const auto profile=producer.value("profile").toObject(),canonical=producer.value("canonical48").toObject();
            const auto clock=canonical.value("nativeClock48").toObject(),local=canonical.value("localReceipt48").toObject();
            if(producer.value("version")!=1||producer.value("binding")!=binding||
                C::hash(profile)!=plan.value("profileFingerprint")||profile.value("clock")!=clock||
                profile.value("runtimeManifestSha256")!=m.value("consent").toObject().value("audio48RuntimeFingerprint")||
                profile.value("localRuntimeIdentity")!=local.value("localRuntimeIdentity")||
                clock.value("digest")!=plan.value("digest")||clock.value("sourceDurationMs")!=plan.value("sourceMs")||
                clock.value("nativeSampleRate")!=48000||clock.value("nativeFrameCount").toInteger(-1)!=plan.value("sourceMs").toInteger()*48||
                canonical.value("status")!="observed"||canonical.value("queueQualified")!=false||receipt.value("status")!="partial"||
                local.value("coverageBasis")!="decoded_pcm_interval_only"||local.value("metricsClock")!="derived_asr_pcm16k"||
                C::hash(canonical.value("evidence").toObject())!=local.value("evidenceSha256"))return {};
        }else if(audio){
            const auto clock=producer.value("canonical").toObject().value("clock").toObject();
            if(producer.value("binding")!=binding||clock.value("digest")!=plan.value("digest")||
                C::hash(clock)!=plan.value("profileFingerprint")||clock.value("sourceDurationMs")!=plan.value("sourceMs"))return {};
        }else{
            const auto grant=producer.value("recognitionGrant").toObject(),ev=producer.value("evidence").toObject();
            if(grant.value("project")!=binding.value("project")||grant.value("asset")!=aid||
                grant.value("owner")!=binding.value("owner")||grant.value("rowHash")!=binding.value("rowHash")||
                grant.value("generation").toString()!=QString::number(binding.value("generation").toInteger(-1))||
                ev.value("sourceSha256")!=plan.value("digest")||ev.value("maxCueEndMs")!=receipt.value("authoredClockEndMs")||
                ev.value("cues").toArray().size()!=receipt.value("cues").toInteger(-1))return {};
        }
        QJsonObject result{{"coverage",receipt.value("coverageBasis")},{"observedMs",receipt.value("observedMs")},
            {"cues",receipt.value("cues")},{"freshness","recorded_not_rechecked"}};
        if(audio)result["audio"]=producer.value(audio48?"canonical48":"canonical").toObject().value("evidence").toObject().value("status");
        if(audio48){result["nativeSampleRate"]=48000;result["speechTiming"]="derived_estimate";}
        if(!audio)result["authoredClockEndMs"]=receipt.value("authoredClockEndMs");
        return result;
    }
    const auto cat=db.get(C::catalogSpace,item.value("catalogKey").toString());
    if(cat.value("project")!=m.value("project")||cat.value("asset")!=aid||
       cat.value("assetRowHash")!=C::descriptor(m,aid).value("rowHash")||
       cat.value("digest")!=item.value("digest")||cat.value("profile")!=item.value("profile")||
       !C::pointersValid(cat.value("pointers").toArray()))return {};
    int frames=0,points=0,cues=0;QString speech;bool observed=false;
    for(auto v:item.value("chunks").toArray()){
        const auto c=v.toObject();const auto rid=c.value("receiptId").toString();
        if(rid.isEmpty())continue;
        bool current=false;
        for(auto p:cat.value("pointers").toArray())if(p.toObject().value("receiptId")==rid)current=true;
        const auto r=db.get(C::receiptSpace,rid);
        if(!current||!C::fingerprint(rid)||C::hash(r)!=rid||r.value("project")!=m.value("project")||
           r.value("asset")!=aid||r.value("assetRowHash")!=cat.value("assetRowHash")||
           r.value("digest")!=cat.value("digest")||r.value("profileFingerprint")!=C::hash(cat.value("profile").toObject()))return {};
        const auto coverage=r.value("coverage").toObject(),visual=coverage.value("visual").toObject(),
            audio=coverage.value("audio").toObject();
        qint64 f,p,n;
        if(!C::n(visual.value("capturedPoints"),f,C::maxQueueFrames)||
           !C::n(visual.value("plannedPoints"),p,C::maxQueueFrames)||f>p||
           !C::n(audio.value("cueCount"),n,MultimodalEvidence::maxSpeech))return {};
        frames+=int(f);points+=int(p);cues+=int(n);observed=true;
        const auto next=audio.value("decodeStatus")=="no_audio_track"?QString("no_audio_track"):audio.value("asrStatus").toString();
        if(speech.isEmpty())speech=next;else if(speech!=next)speech="unknown";
    }
    if(!observed)return {};
    return {{"frames",frames},{"plannedPoints",points},{"cues",cues},
        {"audio",QStringList{"estimated_cues","silence","no_clear_words","not_requested","no_audio_track","unknown"}.contains(speech)?speech:QString("unknown")},
        {"coverage","sample_points_only"},{"freshness","recorded_not_rechecked"}};
}
}
Queue currentQueue(Store&db,const QString&project){
    if(!C::id(project))return {};
    // A pointer is navigation only. Always independently verify owner/state.
    // Legacy A2 queues without a view pointer remain discoverable locally.
    const auto remembered=db.get(pointerSpace,project);
    Queue found;
    if(remembered.value("project")==project){
        const auto key=remembered.value("queue").toString();
        found=load(db,project,key);
        // An invalid selected pointer may not substitute a historic whole queue.
        if(!db.get(C::selectedQueueSpace,key).isEmpty())return found;
    }
    if(!found.key.isEmpty())return found;
    int visited=0;QSet<QString> seen;
    db.visitNewest("chat/"+project,[&](const QString&,const QJsonObject&m){
        if(++visited>128)return false;
        const auto key=m.value("sourceUnderstandingQueue").toString();
        if(m.value("role")!="user"||!C::fingerprint(key)||seen.contains(key))return true;
        seen.insert(key);const auto candidate=load(db,project,key);
        if(candidate.key.isEmpty())return true;
        // Latest actual owner wins, including queues created through legacy
        // A2 entry. Never choose a model-supplied or foreign queue ID.
        found=candidate;return false;
    });
    return found;
}
void remember(Store&db,const QString&project,const QString&queue){
    if(!load(db,project,queue).key.isEmpty())db.put(pointerSpace,project,{{"project",project},{"queue",queue}});
}
namespace {
QString ownerBinding(const Store&db,const QString&project,const QString&owner){
    const auto m=db.get("chat/"+project,owner);
    if(m.value("role")!="user"||m.value("analysisOnly")!=true||m.value("sourceRecognitionUiVersion")!=1||
       !C::consentValid(m.value("sourceUnderstandingConsent").toObject())||
       !m.value("sourceUnderstandingBasis").isObject())return {};
    QJsonObject binding{{"basis",m.value("sourceUnderstandingBasis")},{"consent",m.value("sourceUnderstandingConsent")},
        {"connection",m.value("connectionId")},{"model",m.value("requestedModel")}};
    if(C::selectedMarker(m)){
        const auto c=m.value("sourceUnderstandingConsent").toObject();
        if(!C::selectedConsent(c)||m.value("analysisRequest")!=C::selectedRequest(c))return {};
        binding["request"]=m.value("analysisRequest");
    }
    return C::hash(binding);
}
}
QJsonObject frozenSources(const Store&db,const QString&project,const QString&owner){
    if(!C::id(project)||!C::id(owner))return {};
    auto proof=db.get(proofSpace,project+"/"+owner);
    const auto stamp=proof.take("proof").toString(),binding=ownerBinding(db,project,owner);
    if(!C::fingerprint(stamp)||C::hash(proof)!=stamp||!C::fingerprint(binding)||proof.value("binding")!=binding||
       proof.value("version")!=1||proof.value("project")!=project||proof.value("owner")!=owner)return {};
    return proof.value("sources").toObject();
}
void freezeSources(Store&db,const QString&project,const QString&owner,const QJsonObject&stamps){
    const auto binding=ownerBinding(db,project,owner);
    require(C::id(project)&&C::id(owner)&&C::fingerprint(binding)&&!stamps.isEmpty(),"素材识别范围待核对。");
    QJsonObject proof{{"version",1},{"project",project},{"owner",owner},{"binding",binding},{"sources",stamps}};
    proof["proof"]=C::hash(proof);
    const auto key=project+"/"+owner;const auto old=db.get(proofSpace,key);
    require(old.isEmpty()||old==proof,"素材识别范围已变化。");
    if(old.isEmpty())db.put(proofSpace,key,proof);
}
QJsonObject descriptors(const QJsonObject&document){
    QJsonObject out;int count=0;
    for(auto v:document.value("assets").toArray()){
        const auto a=v.toObject();if(!Edit::isImportedAsset(a))continue;
        if(++count>C::maxAssets)return {};
        if(eligible(a))out[a.value("id").toString()]=a.value("path");
    }
    return out;
}
QJsonObject physicalStamps(const QJsonObject&descriptors){
    QJsonObject out;
    for(auto it=descriptors.constBegin();it!=descriptors.constEnd();++it){
        const auto path=it.value().toString();
        // Metadata-only local check on a worker, never decode/hash/send here.
        const auto first=SourceAudioCache::strongFileStamp(path),sig=analysisFileSignature(path),
            after=SourceAudioCache::strongFileStamp(path);
        if(first!=after)return {};
        out[it.key()]=QJsonObject{{"signature",sig},{"stamp",after}};
    }
    return out;
}
static QJsonObject selectedDescriptors(const QJsonObject&document,const QStringList&ids,const QString&selectionHash,bool ordinary=false){
    if(selectionHash.isEmpty())return ids.isEmpty()?descriptors(document):QJsonObject{};
    if(!C::fingerprint(selectionHash)||selectionHash!=C::selectedDigest(document,ids))return {};
    QJsonObject selected;
    for(const auto&id:ids){
        const auto row=C::assetRow(document,id);
        if(!selectedEligible(row,ordinary))return {};
        selected[id]=row.value("path");
    }
    return selected;
}
bool stampsValid(const QJsonObject&document,const QJsonObject&stamps,const QString&selectionHash,bool ordinary){
    const auto wanted=selectedDescriptors(document,selectionHash.isEmpty()?QStringList{}:stamps.keys(),selectionHash,ordinary);
    if(wanted.isEmpty()||wanted.keys()!=stamps.keys())return false;
    for(auto it=stamps.constBegin();it!=stamps.constEnd();++it){
        const auto r=it.value().toObject();
        if(!selectionHash.isEmpty()&&(r.value("stamp").toString().isEmpty()||r.value("signature").toString().isEmpty()))return false;
        if(r.size()!=2||!r.value("stamp").isString()||!r.value("signature").isString())return false;
    }
    return true;
}
bool canResume(Store&db,const Queue&q,const QJsonObject&snapshot){
    if(q.manifest.contains("selectedImportedHash")||q.key.isEmpty()||q.active||q.state.value("runAllowed")==true||snapshot.isEmpty()||
       q.manifest.value("revision")!=snapshot.value("revision")||q.manifest.value("consent")!=snapshot.value("consent")||
       q.job.value("sourceRecognitionOwnerStale")==true)return false;
    const auto original=db.get("chat/"+q.manifest.value("project").toString(),q.manifest.value("owner").toString());
    if(original.value("sourceRecognitionUiVersion")!=1||frozenSources(db,q.manifest.value("project").toString(),q.manifest.value("owner").toString()).isEmpty())return false;
    const auto rows=q.state.value("items").toObject();
    for(auto it=rows.constBegin();it!=rows.constEnd();++it){
        const auto item=it.value().toObject();
        if(item.value("state")=="queued"||(item.contains("localPlan")&&item.value("state")=="failed"))return true;
        for(auto v:item.value("chunks").toArray()){
            const auto state=v.toObject().value("state").toString();
            if(QStringList{"queued","failed","interrupted"}.contains(state))return true;
        }
    }
    return false;
}
QVariantMap projectView(Store&db,const QJsonObject&doc,const Queue&q,const QJsonObject&snapshot,bool enabled,bool busy){
    const auto project=doc.value("id").toString();QJsonArray rows;int total=0,eligibleCount=0,selectable=0,processed=0,partial=0;
    auto consent=snapshot.value("consent").toObject();
    const bool scoped=q.manifest.contains("selectedImportedHash");
    const bool ordinary=q.owner.value("sourceRecognitionEntryOrigin")==1;
    if(scoped){
        const auto selectionHash=q.manifest.value("selectedImportedHash").toString();
        const auto oldConsent=q.manifest.value("consent").toObject();
        if(consent.value("mode")!="selected_imported"){
            if(C::selectedCacheNamespace(oldConsent))consent=C::scopeSelectedConsent(consent,selectionHash);
            else {consent["mode"]="selected_imported";consent["selectedImportedHash"]=selectionHash;}
        }
    }
    const bool current=!q.key.isEmpty()&&!snapshot.isEmpty()&&q.manifest.value("project")==project&&
        q.job.value("sourceRecognitionOwnerStale")!=true&&
        C::manifestCurrent(db,q.manifest,{project,q.state.value("activeOwner").toString(),
            doc.value("revision").toInteger(-1),consent,[]{return true;}});
    const bool settled=!scoped||!C::completedSelectedBasis(db,project,q.key,q.manifest,q.state).isEmpty();
    for(auto v:doc.value("assets").toArray()){
        const auto a=v.toObject();if(!Edit::isImportedAsset(a))continue;
        ++total;if(eligible(a))++eligibleCount;if(selectedEligible(a))++selectable;
        if(rows.size()>=C::maxAssets)continue;
        const auto aid=a.value("id").toString();const auto item=C::item(q.state,aid);
        const bool handle=eligible(a)||(ordinary&&selectedEligible(a,true));
        QString state=handle?"waiting":"unsupported";
        if(handle&&!q.key.isEmpty()){
            if(scoped&&!q.manifest.value("assets").toObject().contains(aid))state="outside";
            else if(!current||C::descriptor(q.manifest,aid).value("rowHash")!=C::hash(a))state="stale";
            else{
                const auto actual=item.value("state").toString();
                if(actual=="complete"){state="processed";++processed;}
                else if(actual=="partial"){state="partial";++partial;}
                else if(actual=="running")state=q.active?"running":"retry";
                else if(q.active&&q.job.value("analysisAssetId")==aid)state="running";
                else if(actual=="queued"||actual=="ready")state="waiting";
                else if(actual.startsWith("unsupported_"))state="unsupported";
                else if(actual=="source_unavailable")state="stale";
                else state="retry";
            }
        }
        QJsonObject row{{"assetId",aid},{"name",a.value("name")},{"state",state},{"selectable",selectedEligible(a)}};
        if(current&&(state=="processed"||state=="partial")){
            const bool accepted=q.active||(settled&&(!scoped||a.value("kind")!="video"||
                !C::selectedVideoReceipt(db,q.manifest,q.state,a).isEmpty()));
            const auto coverage=accepted?recordedCoverage(db,q.manifest,aid,item):QJsonObject{};
            if(!accepted||(coverage.isEmpty()&&item.contains("localPlan"))){
                if(state=="processed")--processed;else --partial;
                row["state"]="stale";
            }else if(!coverage.isEmpty())row["observed"]=coverage;
        }
        rows.append(row);
    }
    const bool active=q.active,paused=db.get("paused",project).value("value").toBool();
    return QJsonObject{{"enabled",enabled},{"routeAvailable",!snapshot.isEmpty()},{"active",active},{"paused",paused},{"projectId",project},
        {"scopeHash",snapshot.isEmpty()?QString{}:C::hash(snapshot)},{"selectedQueue",scoped},
        {"canChoose",enabled&&!paused&&!snapshot.isEmpty()&&!busy&&!active&&selectable>0&&total<=C::maxAssets},
        {"canStart",enabled&&!paused&&!snapshot.isEmpty()&&!busy&&!active&&eligibleCount>0&&total<=C::maxAssets},
        {"canResume",enabled&&!paused&&!busy&&current&&canResume(db,q,snapshot)},
        {"canStop",active&&!q.job.isEmpty()&&(q.job.value("status")=="running"||(scoped&&q.job.value("status")=="queued"))},
        {"total",total},{"eligible",eligibleCount},{"processed",processed},{"partial",partial},
        {"limitExceeded",total>C::maxAssets},{"scopeStale",!q.key.isEmpty()&&!current},{"rows",rows}}.toVariantMap();
}
} // namespace SourceRecognitionView

namespace V=SourceRecognitionView;
namespace C=SourceUnderstandingCatalog;
namespace {
// Choosing a candidate is independent of the experimental execution gates.
// Only inspect the imported row. No stat, hashing of files or credential read.
QString entryIssue(const QJsonObject &row,const QString &label){
    const auto kind=row.value("kind").toString(),path=row.value("path").toString();
    if(kind!="video"&&kind!="audio"&&kind!="subtitle")return "暂不支持此类型";
    if(label.isEmpty())return "文件名无法核对";
    if(!QDir::isAbsolutePath(path)||!C::fingerprint(row.value("contentId").toString()))return "需重新导入";
    if(kind=="audio"&&!path.endsWith(".wav",Qt::CaseInsensitive))return "音频仅支持 WAV";
    if(kind=="subtitle"&&row.value("imported")!=true)return "需重新导入";
    if(kind=="subtitle"&&!path.endsWith(".srt",Qt::CaseInsensitive))return "字幕仅支持 SRT";
    const auto bytes=row.value("size").toInteger(-1);
    if(bytes<1)return "文件大小待核对";
    if(kind=="subtitle")return bytes>C::maxLocalSrtBytes?QStringLiteral("字幕超过 4 MiB"):QString{};
    const auto duration=row.value("durationMs").toInteger(-1);
    if(duration<=0)return "时长待核对";
    if(duration>600000)return "超过 10 分钟";
    if(kind=="audio"&&(bytes<44||bytes>C::maxLocalWavBytes))return "WAV 大小不符";
    if(bytes>C::maxSourceBytes)return "超过 1 GiB";
    return {};
}
QString entryName(QString name){
    name.replace(u'\\',u'/');
    name=name.section(u'/',-1);
    static const QRegularExpression controls(QStringLiteral("[\\p{Cc}\\p{Cf}]"));
    name.remove(controls);
    return name.trimmed().isEmpty()||name.size()>512?QString{}:name;
}
}

// This API has no approve operation. A scope key identifies document metadata,
// never a queue/consent token. A review returns ONLY the checked rows or none.
QVariantMap Studio::selectedRecognitionEntry(const QString &project,const QString &action,
                                               const QVariantList &values,const QString &basis)const{
    const bool review=action=="review";
    const auto response=[&](const QString &state,QJsonObject out={}){
        out["state"]=state;
        if(review)Diagnostics::record("source_recognition.selection_review",
            {{"state",state},{"assetCount",int(out.value("rows").toArray().size())}});
        return out.toVariantMap();
    };
    try{
        if(!review&&(action!="pick"||!values.isEmpty()||!basis.isEmpty()))return response("stale");
        if(shuttingDown||!C::id(project)||project=="home"||projectId()!=project||scope()!=project)return response("stale");
        if(busy()||normalRoleUiOwnsPending()||!sourceComposeContinuation.isEmpty()||
           !selectedRecognition.owner.isEmpty()||!sourceRecognitionPrepared.isEmpty())return response("busy");
        if(review&&(values.isEmpty()||values.size()>C::maxAssets||!C::fingerprint(basis)))return response("stale");
        QStringList ids;
        for(const auto &v:values){
            if(v.metaType().id()!=QMetaType::QString||!C::id(v.toString())||ids.contains(v.toString()))return response("stale");
            ids.append(v.toString());
        }
        const auto doc=C::actualDocument(const_cast<Store&>(db),project,current.value("revision").toInteger(-1));
        QJsonArray imported,order;
        for(const auto &v:doc.value("assets").toArray()){
            const auto row=v.toObject();
            if(!Edit::isImportedAsset(row))continue;
            if(imported.size()>=C::maxAssets)return response("limit");
            imported.append(row);order.append(row.value("id"));
        }
        const auto owner=C::ownerBasisFor(doc);
        if(owner.isEmpty())return response("stale");
        if(imported.isEmpty())return response(review?"stale":"empty");
        const auto key=C::hash({{"type","selection_review_v1"},{"document",owner},{"order",order}});
        if(review&&(key!=basis||!C::fingerprint(C::selectedDigest(doc,ids))))return response("stale");
        QJsonArray rows;
        int ordinal=0,videos=0,audio=0,subtitles=0;
        qint64 selectedBytes=0;bool overBudget=false;
        for(const auto &v:imported){
            const auto a=v.toObject();
            const auto id=a.value("id").toString(),kind=a.value("kind").toString();
            ++ordinal;
            if(review&&!ids.contains(id))continue;
            const auto name=entryName(a.value("name").toString()),reason=entryIssue(a,name);
            if(review&&!reason.isEmpty())return response("stale");
            if(review){
                const auto bytes=a.value("size").toInteger();
                if(bytes>2*C::maxSourceBytes-selectedBytes)overBudget=true;
                else selectedBytes+=bytes;
            }
            rows.append(QJsonObject{{"assetId",id},{"ordinal",ordinal},{"name",name},{"kind",kind},{"reason",reason}});
            if(kind=="video")++videos;
            else if(kind=="audio")++audio;
            else if(kind=="subtitle")++subtitles;
        }
        QJsonObject out{{"basis",key},{"total",int(imported.size())},{"rows",rows}};
        if(!review)return response("pick",out);
        if(rows.size()!=ids.size()||videos+audio+subtitles!=ids.size())return response("stale");
        out["excluded"]=int(imported.size()-rows.size());
        out["videoCount"]=videos;out["audioCount"]=audio;out["subtitleCount"]=subtitles;
        // Never infer a connection from another project or silently substitute
        // a fallback after deletion. Registry data cannot attest a live service.
        const bool paused=db.get("paused",project).value("value").toBool();
        out["paused"]=paused;
        out["capability"]="blocked";
        out["reason"]=paused?"队列已暂停":overBudget?"本批超过 2 GiB":"本批需含视频";
        if(videos){
            const auto pinned=prefs.value("editorProjectRoutes").toObject().value(project).toObject().value("connectionId").toString();
            const auto cid=activeConnectionId();
            const auto saved=db.get("connections",cid);
            QString service;
            if(!pinned.isEmpty()&&cid!=pinned)service="missing";
            else if(cid.isEmpty())service="none";
            else if(cid=="local"||saved.value("kind")=="local")service="local";
            else if(saved.value("id")!=cid)service="missing";
            else if(saved.value("kind")!="api"||saved.value("authMode")=="official"||!C::id(cid))service="unsupported";
            else{
                const auto model=chatModel(cid,false,project);
                const auto route=SourceUnderstandingPlanProof::recognitionRoute(saved,model);
                const auto finalURL=SourceUnderstandingPlanProof::ordinaryRecognitionDestination(saved.value("endpoint").toString());
                if(model.trimmed().isEmpty())service="model";
                else if(route.isEmpty()||finalURL.isEmpty())service="incompatible";
                else service=saved.value("hasKey").toBool()?QStringLiteral("unchecked"):QStringLiteral("no_key_record");
            }
            out["service"]=service;
            if(!paused&&!overBudget){
                if(service!="unchecked"){out["capability"]="configure";out["reason"]="请配置兼容视觉服务";}
                else if(sourceRecognitionRequestSnapshot({},C::selectedDigest(doc,ids),true).isEmpty())
                    out["reason"]="当前范围或连接不兼容";
                else{out["capability"]="prepare";out["reason"]=audio?"WAV 仅支持单声道 PCM16 16kHz":"";}
            }
        }
        return response("review",out);
    }catch(...){return response("unavailable");}
}

namespace {
// Before confirmation only metadata may be read. A content pass is a
// separate, one-shot operation bound to all approved file identities.
QJsonObject entryPhysical(const QJsonObject&doc,const QJsonObject&paths,const std::shared_ptr<std::atomic_bool>&cancel,
                          const std::shared_ptr<std::atomic_bool>&shutdown,const QJsonObject&approved={},const QString&probe={})try{
    const bool inspect=!approved.isEmpty();
    const auto live=[cancel,shutdown]{return !cancel->load()&&!shutdown->load();};
    if(!live()||paths.isEmpty()||inspect!=!probe.isEmpty())return {};
    const auto first=V::physicalStamps(paths);
    if(first.keys()!=paths.keys()||(inspect&&first!=approved))return {};
    const auto stopped=[&]{return !live();};
    const auto probeSha=inspect?SourceAudioCache::stableRuntimeDigest(probe,stopped):QString{};
    if(inspect&&probeSha.isEmpty())return {};

    for(auto it=paths.constBegin();it!=paths.constEnd();++it){
        const auto row=C::assetRow(doc,it.key());const auto path=it.value().toString(),kind=row["kind"].toString();
        const QFileInfo info(path);
        const auto digest=row["contentId"].toString();
        if(!live()||first.value(it.key()).toObject().value("stamp").toString().isEmpty()||
           !info.isAbsolute()||!info.isFile()||info.isSymLink()||info.size()!=row["size"].toInteger(-1))return {};
        if(!inspect)continue;
        const auto frozen=approved.value(it.key()).toObject();
        const auto current=[&]{return live()&&SourceAudioCache::strongFileStamp(path)==frozen.value("stamp").toString()
            &&analysisFileSignature(path)==frozen.value("signature").toString();};
        if(!current())return {};
        SourceProfileProbe::Options options;
        options.ffprobe=probe;options.ffprobeSha256=probeSha;options.sourceSha256=digest;
        options.cancelled=stopped;options.current=current;
        if(kind=="audio"){
            const auto clock=SourceNativePcmClock::observe(path,digest,current);
            if(!clock||!current())return {};
            const auto report=SourceProfileProbe::inspect(path,options,
                {SourceProfileProbe::SelectionMode::NoStream,-1},{SourceProfileProbe::SelectionMode::AbsoluteIndex,0});
            if(clock->corroborate(report,row.value("durationMs").toInteger()).isEmpty())return {};
        }else if(kind=="subtitle"){
            QFile file(path);
            if(info.size()>AuthoredTimedText::maxFileBytes||!file.open(QIODevice::ReadOnly)||!current())return {};
            const auto bytes=file.read(AuthoredTimedText::maxFileBytes+1);
            if(!current()||bytes.size()!=info.size()||!file.atEnd())return {};
            const AuthoredTimedText::Binding binding{doc["id"].toString(),it.key(),it.key(),1,QByteArray::fromHex(digest.toLatin1())};
            if(AuthoredTimedText::parse(bytes,binding,[&](const auto&){
                return live()?AuthoredTimedText::Currentness::Current:AuthoredTimedText::Currentness::Cancelled;
            }).status!=AuthoredTimedText::Status::Ok)return {};
        }else{
            if(kind!="video"||SourceAudioCache::fileDigest(path,stopped)!=digest||!current())return {};
            const auto report=SourceProfileProbe::inspect(path,options);
            int video=0,audio=0;
            for(auto value:report.value("streams").toArray()){
                const auto stream=value.toObject();
                if(stream.value("type")=="video"){++video;if(stream.value("attachedPicture")!=false)return {};}
                else if(stream.value("type")=="audio")++audio;
                else continue;
                if(stream.value("startPtsMicrosFloor")!=0)return {};
            }
            if(report.value("status")!="metadata_observed"||video!=1||audio>1||
               report.value("formatOriginMicros")!=0||!report.value("formatDurationMicros").isDouble()||
               qAbs(report.value("formatDurationMicros").toInteger()-row["durationMs"].toInteger()*1000)>1000)return {};
        }
    }
    return live()&&V::physicalStamps(paths)==first?first:QJsonObject{};
}catch(...){return {};}
}
QString Studio::prepareEntryConsent(const QString&project,const QVariantList&values,const QString&basis){
    if(!entryCycle.isEmpty())return {};
    const auto review=selectedRecognitionEntry(project,"review",values,basis);
    if(review.value("capability").toString()!="prepare"||!AudioTiming::installedSelectionRuntime(helperPath()))return {};
    QStringList ids;for(const auto&v:values)ids.append(v.toString());
    const auto doc=db.get("documents",project);
    const auto digest=C::selectedDigest(doc,ids);
    if(digest.isEmpty())return {};
    const auto snapshot=sourceRecognitionRequestSnapshot({},digest,true);
    SelectedRecognitionContext context{snapshot,selectedRecognitionConnection(snapshot),true};
    const auto secret=context.connection.value("apiKey").toString();
    const auto route=snapshot.value("route").toObject();
    const auto finalURL=snapshot.value("finalVisualEndpoint").toString();
    const auto leaks=[&](const QString&s){return !secret.isEmpty()&&(s==secret||(secret.size()>=8&&s.contains(secret)));};
    if(!selectedRecognitionContextCurrent(context)||secret.isEmpty()||finalURL.isEmpty()||leaks(finalURL)||leaks(route.value("endpoint").toString())||
       leaks(route.value("visionModel").toString())||leaks(route.value("selectedModel").toString())||
       leaks(route.value("connectionId").toString())||V::currentQueue(db,project).active)return {};
    const auto paths=V::selectedDescriptors(doc,ids,digest,true);
    if(paths.isEmpty())return {};
    Diagnostics::record("source_recognition.entry_metadata");
    const auto cycle=newId();const auto epoch=++sourceRecognitionPreviewEpoch;
    auto cancel=std::make_shared<std::atomic_bool>(false);
    entryReadCancel=cancel;entryCycle=cycle;startedEntryCycle.clear();
    selectedRecognitionPreview=std::move(context);
    sourceRecognitionPrepared={{"state","preparing"},{"action","selected"},{"snapshot",snapshot}};
    auto* watch=new QFutureWatcher<QJsonObject>(this);
    connect(watch,&QFutureWatcherBase::finished,this,[this,watch,cycle,epoch,snapshot,digest]{
        watch->deleteLater();
        if(entryCycle!=cycle||epoch!=sourceRecognitionPreviewEpoch)return;
        const auto stamps=watch->result();
        if(!selectedRecognitionContextCurrent(selectedRecognitionPreview)||busy()||normalRoleUiOwnsPending()||
           !sourceComposeContinuation.isEmpty()||!V::stampsValid(db.get("documents",scope()),stamps,digest,true)){
            discardEntryConsent(cycle);return;
        }
        sourceRecognitionPrepared={{"state","ready"},{"action","selected"},{"snapshot",snapshot},{"sources",stamps}};
        emit sourceRecognitionChanged();
    });
    watch->setFuture(QtConcurrent::run([doc,paths,cancel,shutdown=appShutdown]{return entryPhysical(doc,paths,cancel,shutdown);}));
    return cycle;
}
QVariantMap Studio::entryConsent(const QString&cycle)const{
    if(!cycle.isEmpty()&&cycle==startedEntryCycle)return {{"state","started"}};
    if(cycle.isEmpty()||cycle!=entryCycle)return {{"state","stale"}};
    if(!selectedRecognitionContextCurrent(selectedRecognitionPreview)){
        if(selectedRecognition.context.ordinary&&sourceRecognitionPrepared.value("state")=="confirming")return {{"state","confirming"}};
        return {{"state","stale"}};
    }
    auto view=recognitionConsentView();view.remove("token");
    if(view.value("state").toString()=="ready"){
        const auto snapshot=selectedRecognitionPreview.snapshot;
        const auto finalURL=snapshot.value("finalVisualEndpoint").toString();
        if(finalURL.isEmpty()||sourceRecognitionPrepared.value("snapshot")!=snapshot||
           view.value("providerHost").toString()!=finalURL)return {{"state","stale"}};
        view["projectId"]=snapshot.value("project").toString();
    }
    return view;
}
void Studio::confirmEntryConsent(const QString&cycle){
    if(cycle.isEmpty()||cycle!=entryCycle||sourceRecognitionPrepared.value("state")!="ready"||
       !selectedRecognitionContextCurrent(selectedRecognitionPreview)||busy()||normalRoleUiOwnsPending()||
       !sourceComposeContinuation.isEmpty())return;
    const auto snapshot=selectedRecognitionPreview.snapshot,stamps=sourceRecognitionPrepared.value("sources").toObject();
    const auto digest=snapshot.value("consent").toObject().value("selectedImportedHash").toString();
    const auto doc=db.get("documents",scope());
    const auto paths=V::selectedDescriptors(doc,stamps.keys(),digest,true);
    const auto probe=QFileInfo(AudioTiming::executable("ffprobe")).canonicalFilePath();
    if(stamps.isEmpty()||paths.isEmpty()||probe.isEmpty()){discardEntryConsent(cycle);return;}
    Diagnostics::record("source_recognition.entry_confirmed");
    const auto epoch=++sourceRecognitionPreviewEpoch;
    auto cancel=std::make_shared<std::atomic_bool>(false);entryReadCancel=cancel;
    sourceRecognitionPrepared["state"]="confirming";
    emit sourceRecognitionChanged();
    if(cycle!=entryCycle||epoch!=sourceRecognitionPreviewEpoch)return;
    auto* watch=new QFutureWatcher<QJsonObject>(this);
    connect(watch,&QFutureWatcherBase::finished,this,[this,watch,cycle,epoch,snapshot,stamps,digest]{
        watch->deleteLater();
        if(cycle!=entryCycle||epoch!=sourceRecognitionPreviewEpoch)return;
        const bool sameSource=watch->result()==stamps&&!stamps.isEmpty();
        if(sameSource&&selectedRecognitionContextCurrent(selectedRecognitionPreview)&&
           !busy()&&!normalRoleUiOwnsPending()&&sourceComposeContinuation.isEmpty())
            requestSourceUnderstandingQueue({},true,{{"snapshot",snapshot},{"sources",stamps},{"selectedImportedHash",digest}},true);
        if(cycle==entryCycle){
            Diagnostics::record("source_recognition.entry_declined",{{"reason",sameSource?"context_changed":"source_mismatch"}});
            discardEntryConsent(cycle);
        }
    });
    watch->setFuture(QtConcurrent::run([doc,paths,cancel,stamps,probe,shutdown=appShutdown]{
        return entryPhysical(doc,paths,cancel,shutdown,stamps,probe);
    }));
}
void Studio::discardEntryConsent(const QString&cycle){
    if(cycle.isEmpty()||cycle!=entryCycle)return;
    if(entryReadCancel)entryReadCancel->store(true);
    entryReadCancel.reset();entryCycle.clear();++sourceRecognitionPreviewEpoch;
    Diagnostics::record("source_recognition.entry_retired");
    sourceRecognitionPrepared={};selectedRecognitionPreview={};emit sourceRecognitionChanged();
}

bool Studio::sourceRecognitionUiEnabled()const{
    return qEnvironmentVariableIntValue("ANTCUT_SOURCE_UNDERSTANDING_ENABLE")==1;
}
namespace {
bool ordinaryEntryQueue(const Store&db,const V::Queue&q,const QString&project){
    const auto owner=q.owner.value("id").toString(),job=q.job.value("id").toString();
    const auto proof=C::selectedOrigin(project,owner,q.owner.value("analysisRequest"));
    return C::id(owner)&&C::id(job)&&q.owner.value("sourceRecognitionEntryOrigin")==1&&
        q.manifest.value("project")==project&&q.manifest.value("owner")==owner&&
        C::selectedJobBound(db,q.job)&&db.get("sourceRecognitionManager/v1/entryOrigin",owner)==proof&&
        db.get(C::selectedOriginSpace,owner)==proof;
}
}
void Studio::stopEntryRecognition(const QString&project,const QString&queueId,
                                  const QString&expectedJob,double uiActionUtcMs){
    const auto receivedUtcMs=QDateTime::currentMSecsSinceEpoch();
    QElapsedTimer elapsed;elapsed.start();
    const auto projectTag=Diagnostics::id(project),jobTag=Diagnostics::id(expectedJob);
    QJsonObject received{{"projectId",projectTag},{"jobId",jobTag},{"receivedUtcMs",receivedUtcMs}};
    // The UI wall stamp is diagnostic only; missing/skewed values never affect authorization.
    const auto uiDelay=double(receivedUtcMs)-uiActionUtcMs;
    if(uiDelay>=0&&uiDelay<=60000)received["uiToNativeWallMs"]=qint64(uiDelay);
    Diagnostics::record("source_recognition.entry_stop_received",received);
    const auto reject=[&](const QString&reason){
        Diagnostics::record("source_recognition.entry_stop_rejected",{{"projectId",projectTag},{"jobId",jobTag},
            {"reason",reason},{"elapsedNs",elapsed.nsecsElapsed()}});
    };
    safe([&]{
        if(!C::id(project)||!C::fingerprint(queueId)||!C::id(expectedJob)){
            reject("identity_missing");return;
        }
        if(shuttingDown||sourceRecognitionUiEnabled()||project!=projectId()||project!=scope()){
            reject("view_not_current");return;
        }
        // A Stop action may not discover another queue or reinterpret an old view.
        const auto pointer=db.get(V::pointerSpace,project);
        if(pointer.value("project")!=project||pointer.value("queue")!=queueId){
            reject("queue_not_current");return;
        }
        const auto q=V::currentQueue(db,project);
        if(q.key!=queueId||!ordinaryEntryQueue(db,q,project)||q.owner.value("sourceRecognitionUiVersion")!=1||
           q.job.value("id")!=expectedJob||q.job.value("scope")!=project||q.job.value("projectId")!=project||
           q.job.value("sourceUnderstandingQueue")!=queueId||q.job.value("messageId")!=q.owner.value("id")){
            reject("shown_job_changed");return;
        }
        if(!q.active||!QStringList{"queued","running"}.contains(q.job.value("status").toString())){
            reject("job_not_active");return;
        }
        stopJob(expectedJob,false,true);pump();emit sourceRecognitionChanged();
    });
}
QVariantMap Studio::sourceRecognitionView()const{
    // Called only while the one dialog is open, coalesced by its existing
    // project/jobs/settings notifications; never a per-tile getter.
    const auto pid=current.value("id").toString();const auto doc=db.get("documents",pid);
    auto& store=const_cast<Store&>(db);
    const auto q=V::currentQueue(store,pid);
    const bool ordinary=ordinaryEntryQueue(db,q,pid);
    const auto snapshot=ordinary?sourceRecognitionRequestSnapshot({},q.manifest.value("selectedImportedHash").toString(),true):
        sourceRecognitionRequestSnapshot({});
    auto view=V::projectView(store,doc,q,snapshot,sourceRecognitionUiEnabled(),busy());
    view["entryQueue"]=ordinary;
    if(ordinary){
        view["queueId"]=q.key;view["jobId"]=q.job.value("id").toString();
        view["selectedIds"]=q.manifest.value("assets").toObject().keys();
        view["queueStatus"]=q.job.value("status").toString();
        // These legacy actions are never exposed solely by entry execution.
        view["canChoose"]=false;view["canStart"]=false;view["canResume"]=false;
        if(sourceRecognitionUiEnabled()){
            const auto legacy=V::projectView(store,doc,q,sourceRecognitionRequestSnapshot({}),true,busy());
            for(auto field:{"canChoose","canStart","canResume","scopeHash"})view[field]=legacy.value(field);
        }
    }
    return view;
}
QVariantMap Studio::sourceRecognitionConsent()const{
    if(!entryCycle.isEmpty())return {{"state","stale"}};
    return recognitionConsentView();
}
QVariantMap Studio::recognitionConsentView()const{
    const auto state=sourceRecognitionPrepared.value("state").toString();
    QJsonObject visible{{"state",state}};
    if(state=="ready"){
        const auto s=sourceRecognitionPrepared.value("snapshot").toObject(),consent=s.value("consent").toObject(),
            budget=consent.value("budget").toObject();
        if(!normalRoleUiOwnsPending())visible.insert("token",sourceRecognitionPrepared.value("token"));
        visible.insert("model",s.value("route").toObject().value("visionModel"));
        const QUrl provider(s.value("route").toObject().value("endpoint").toString());
        visible.insert("providerHost",provider.host()+(provider.port()>0?QStringLiteral(":")+QString::number(provider.port()):QString{}));
        if(s.value("nativeEntry")==1){
            visible["providerHost"]=s.value("finalVisualEndpoint");
        }else if(sourceRecognitionPrepared.value("action")=="selected"){
            auto destination=provider;
            auto path=destination.path();while(path.endsWith('/'))path.chop(1);
            if(!path.endsWith("/chat/completions"))path+="/chat/completions";
            destination.setPath(path);
            visible["providerHost"]=destination.toString(QUrl::FullyEncoded);
        }
        visible.insert("sourceCount",sourceRecognitionPrepared.value("sources").toObject().size());
        if(sourceRecognitionPrepared.value("action")=="selected")
            visible["selectedIds"]=QJsonArray::fromStringList(sourceRecognitionPrepared.value("sources").toObject().keys());
        if(consent.value("version")==2){
            const auto doc=db.get("documents",s.value("project").toString());
            const auto sources=sourceRecognitionPrepared.value("sources").toObject();
            int videos=0,audio=0,subtitles=0;
            for(auto v:doc.value("assets").toArray()){
                const auto row=v.toObject();if(!sources.contains(row.value("id").toString()))continue;
                if(row.value("kind")=="video")++videos;else if(row.value("kind")=="audio")++audio;else if(row.value("kind")=="subtitle")++subtitles;
            }
            visible["localKinds"]=true;visible["videoCount"]=videos;visible["audioCount"]=audio;visible["subtitleCount"]=subtitles;
        }
        visible.insert("frameCap",budget.value("frames"));visible.insert("postCap",budget.value("remotePosts"));
        visible.insert("action",sourceRecognitionPrepared.value("action"));
    }
    return visible.toVariantMap();
}
void Studio::discardSourceRecognitionPreview(){
    if(!entryCycle.isEmpty())return;
    if(normalRoleUiOwnsPending())return; // Only the matching scoped popup may dismiss.
    if(!sourceComposeContinuation.isEmpty()&&!sourceComposeContinuation.contains("child"))cancelSourceCompose(false);
    if(!sourceRecognitionPrepared.isEmpty())
        Diagnostics::record("source_recognition.consent_discarded",{{"projectId",Diagnostics::id(current.value("id"))}});
    ++sourceRecognitionPreviewEpoch;sourceRecognitionPrepared={};selectedRecognitionPreview={};emit sourceRecognitionChanged();
}
void Studio::prepareSourceRecognition(const QString&action){
    if(!normalRoleUiOwnsPending())prepareSourceRecognitionImpl(action);
}
void Studio::prepareSelectedSourceRecognition(const QVariantList&values,const QString&basis){
    if(normalRoleUiOwnsPending()||!sourceComposeContinuation.isEmpty())return;
    // Invalid or empty input must consume any previous preview, never widen.
    if(values.isEmpty()||values.size()>C::maxAssets||!C::fingerprint(basis)){discardSourceRecognitionPreview();return;}
    QStringList ids;
    for(const auto&v:values){
        if(v.metaType().id()!=QMetaType::QString||!C::id(v.toString())||ids.contains(v.toString())){
            discardSourceRecognitionPreview();return;
        }
        ids.append(v.toString());
    }
    prepareSourceRecognitionImpl("selected",ids,basis);
}
void Studio::prepareSourceRecognitionImpl(const QString&action,const QStringList&ids,const QString&basis){
    if(!entryCycle.isEmpty())return;
    const bool scopedAction=action=="selected";
    if(action=="compose"){
        if(!normalRoleJob.isEmpty()&&sourceComposeContinuation.value("job")==normalRoleJob&&sourceComposeContinuation.value("dialogOpened")!=true)return;
        if(!sourceComposeCurrent()||sourceComposeContinuation.contains("child"))return;
        ++sourceRecognitionPreviewEpoch;sourceRecognitionPrepared={};selectedRecognitionPreview={};
    }else{
        const auto nextEpoch=sourceRecognitionPreviewEpoch+1;
        discardSourceRecognitionPreview();
        if(scopedAction&&nextEpoch!=sourceRecognitionPreviewEpoch)return;
    }
    const auto view=sourceRecognitionView();
    const bool scoped=action=="selected";
    if((!scoped&&action!="start"&&action!="resume"&&action!="compose")||
       !view.value(scoped?"canChoose":action=="resume"?"canResume":"canStart").toBool()||
       (scoped&&(ids.isEmpty()||basis!=view.value("scopeHash").toString()||normalRoleUiOwnsPending()||
                 !sourceComposeContinuation.isEmpty()||!selectedRecognition.owner.isEmpty())))return;
    const auto pid=current.value("id").toString();const auto queue=V::currentQueue(db,pid);
    const auto document=db.get("documents",pid);
    const auto selectionHash=scoped?C::selectedDigest(document,ids):QString{};
    if(scoped&&!C::fingerprint(selectionHash))return;
    const auto snapshot=sourceRecognitionRequestSnapshot(action=="resume"?queue.key:QString{},selectionHash);
    if(snapshot.isEmpty())return;
    const auto d=V::selectedDescriptors(document,ids,selectionHash);
    if(d.isEmpty()){
        if(scoped){sourceRecognitionPrepared={{"state","stale"}};emit sourceRecognitionChanged();}
        return;
    }
    if(scoped){
        selectedRecognitionPreview={snapshot,selectedRecognitionConnection(snapshot)};
        if(!selectedRecognitionContextCurrent(selectedRecognitionPreview)){
            selectedRecognitionPreview={};sourceRecognitionPrepared={{"state","stale"}};emit sourceRecognitionChanged();return;
        }
    }
    const auto epoch=sourceRecognitionPreviewEpoch;
    const auto pairedCycle=action=="compose"&&normalRoleUiOwnsPending()?normalRoleUi.recognition:QString{};
    sourceRecognitionPrepared={{"state","preparing"}};
    if(scoped){sourceRecognitionPrepared["snapshot"]=snapshot;sourceRecognitionPrepared["action"]=action;}
    emit sourceRecognitionChanged();
    if(scoped&&(epoch!=sourceRecognitionPreviewEpoch||normalRoleUiOwnsPending()))return;
    auto *watch=new QFutureWatcher<QJsonObject>(this);
    connect(watch,&QFutureWatcherBase::finished,this,[this,epoch,snapshot,action,pairedCycle,watch,selectionHash]{
        watch->deleteLater();
        if(shuttingDown||epoch!=sourceRecognitionPreviewEpoch||
           (!pairedCycle.isEmpty()&&!normalRoleRecognitionCycleCurrent(pairedCycle)))return;
        const auto stamps=watch->result();const auto queue=snapshot.value("queue").toString();
        const auto doc=db.get("documents",snapshot.value("project").toString());
        bool valid=V::stampsValid(doc,stamps,selectionHash)&&sourceRecognitionRequestSnapshot(queue,selectionHash)==snapshot&&!busy();
        if(!selectionHash.isEmpty())valid&=selectedRecognitionPreview.snapshot==snapshot&&
            selectedRecognitionContextCurrent(selectedRecognitionPreview)&&!normalRoleUiOwnsPending()&&sourceComposeContinuation.isEmpty();
        if(action=="compose")valid&=sourceComposeCurrent()&&sourceComposeContinuation.value("snapshot")==snapshot&&!sourceComposeContinuation.contains("child");
        if(action=="resume")valid&=snapshot.value("priorSources")==stamps;
        if(!pairedCycle.isEmpty())valid&=normalRolePhysicalPreviewMatches(snapshot,stamps);
        if(!valid){
            Diagnostics::record("source_recognition.consent_stale",{{"projectId",Diagnostics::id(current.value("id"))},{"phase","prepare"}});
            if(action=="compose")cancelSourceCompose(false);
            // UI-owned failure is conveyed by the revoked private cycle. Do
            // not repopulate the global slot or overwrite a newer preview
            // installed synchronously by observers of the cancellation.
            if(!pairedCycle.isEmpty())return;
            if(!selectionHash.isEmpty())selectedRecognitionPreview={};
            sourceRecognitionPrepared={{"state","stale"}};emit sourceRecognitionChanged();return;
        }
        Diagnostics::record("source_recognition.consent_ready",{{"projectId",Diagnostics::id(current.value("id"))},
            {"action",action},{"assetCount",stamps.size()}});
        const auto token=C::hash({{"nonce",newId()},{"snapshot",snapshot},{"sources",stamps}});
        sourceRecognitionPrepared={{"state","ready"},{"action",action},{"token",token},{"snapshot",snapshot},{"sources",stamps}};
        emit sourceRecognitionChanged();
    });
    watch->setFuture(QtConcurrent::run([d]{return V::physicalStamps(d);}));
}
void Studio::confirmSourceRecognition(const QString&token){
    if(!normalRoleUiOwnsPending())confirmSourceRecognitionImpl(token);
}
void Studio::confirmSourceRecognitionImpl(const QString&token){
    if(!entryCycle.isEmpty())return;
    if((!sourceComposeContinuation.isEmpty()||sourceRecognitionPrepared.value("action")=="selected")&&
       sourceRecognitionPrepared.value("state")=="confirming")return;
    const auto prepared=sourceRecognitionPrepared;
    const auto snapshot=prepared.value("snapshot").toObject(),expected=prepared.value("sources").toObject();
    const auto queue=snapshot.value("queue").toString();
    const bool compose=prepared.value("action")=="compose";
    const bool scoped=prepared.value("action")=="selected";
    const auto selectionHash=snapshot.value("consent").toObject().value("selectedImportedHash").toString();
    const auto pairedCycle=compose&&normalRoleUiOwnsPending()?normalRoleUi.recognition:QString{};
    if((compose&&(!sourceComposeCurrent()||sourceComposeContinuation.contains("child")))||prepared.value("state")!="ready"||!C::fingerprint(token)||prepared.value("token")!=token||
       snapshot.isEmpty()||sourceRecognitionRequestSnapshot(queue,selectionHash)!=snapshot||busy()||
       db.get("paused",snapshot.value("project").toString()).value("value").toBool()||
       scoped!=!selectionHash.isEmpty()||(scoped&&(!queue.isEmpty()||normalRoleUiOwnsPending()||
            !sourceComposeContinuation.isEmpty()||!selectedRecognition.owner.isEmpty()||
            selectedRecognitionPreview.snapshot!=snapshot||!selectedRecognitionContextCurrent(selectedRecognitionPreview)))||
       (!pairedCycle.isEmpty()&&(!normalRoleRecognitionCycleCurrent(pairedCycle)||!normalRolePhysicalPreviewMatches(snapshot,expected)))){
        Diagnostics::record("source_recognition.consent_stale",{{"projectId",Diagnostics::id(current.value("id"))},{"phase","confirm"}});
        if(compose)cancelSourceCompose(false);
        if(!pairedCycle.isEmpty())return;
        ++sourceRecognitionPreviewEpoch;selectedRecognitionPreview={};sourceRecognitionPrepared={{"state","stale"}};
        emit sourceRecognitionChanged();return;
    }
    const auto d=V::selectedDescriptors(db.get("documents",snapshot.value("project").toString()),
        scoped?expected.keys():QStringList{},selectionHash);
    const auto epoch=++sourceRecognitionPreviewEpoch;
    sourceRecognitionPrepared={{"state","confirming"}};
    if(scoped){sourceRecognitionPrepared["snapshot"]=snapshot;sourceRecognitionPrepared["action"]="selected";}
    emit sourceRecognitionChanged();
    if(scoped&&(epoch!=sourceRecognitionPreviewEpoch||normalRoleUiOwnsPending()))return;
    auto *watch=new QFutureWatcher<QJsonObject>(this);
    connect(watch,&QFutureWatcherBase::finished,this,[this,epoch,snapshot,expected,queue,compose,pairedCycle,watch,selectionHash]{
        watch->deleteLater();
        if(shuttingDown||epoch!=sourceRecognitionPreviewEpoch||
           (!pairedCycle.isEmpty()&&!normalRoleRecognitionCycleCurrent(pairedCycle)))return;
        if(watch->result()!=expected||!V::stampsValid(db.get("documents",snapshot.value("project").toString()),expected,selectionHash)||
           sourceRecognitionRequestSnapshot(queue,selectionHash)!=snapshot||busy()||
           db.get("paused",snapshot.value("project").toString()).value("value").toBool()||
           (!selectionHash.isEmpty()&&(selectedRecognitionPreview.snapshot!=snapshot||
                !selectedRecognitionContextCurrent(selectedRecognitionPreview)||normalRoleUiOwnsPending()||!sourceComposeContinuation.isEmpty()))||(compose&&(!sourceComposeCurrent()||sourceComposeContinuation.contains("child")))||
           (!pairedCycle.isEmpty()&&!normalRolePhysicalPreviewMatches(snapshot,expected))){
            Diagnostics::record("source_recognition.consent_stale",{{"projectId",Diagnostics::id(current.value("id"))},{"phase","source_recheck"}});
            if(compose)cancelSourceCompose(false);
            if(!pairedCycle.isEmpty())return;
            if(!selectionHash.isEmpty())selectedRecognitionPreview={};
            sourceRecognitionPrepared={{"state","stale"}};emit sourceRecognitionChanged();return;
        }
        Diagnostics::record("source_recognition.consent_confirmed",{{"projectId",Diagnostics::id(current.value("id"))},
            {"action",!selectionHash.isEmpty()?QString("selected"):queue.isEmpty()?QString("start"):QString("resume")},{"assetCount",expected.size()}});
        const auto authorityEpoch=selectedRecognitionEpoch;
        sourceRecognitionPrepared={};emit sourceRecognitionChanged();
        if(!selectionHash.isEmpty()&&(epoch!=sourceRecognitionPreviewEpoch||authorityEpoch!=selectedRecognitionEpoch||
            normalRoleUiOwnsPending()||!sourceComposeContinuation.isEmpty())){
            if(selectedRecognitionPreview.snapshot==snapshot&&epoch==sourceRecognitionPreviewEpoch)selectedRecognitionPreview={};
            return;
        }
        // A synchronous dismissal after the signal must not lend this old
        // physical proof to a later owner or clear another preview.
        if(!pairedCycle.isEmpty()&&(epoch!=sourceRecognitionPreviewEpoch||!normalRoleRecognitionCycleCurrent(pairedCycle)))return;
        QJsonObject proof{{"snapshot",snapshot},{"sources",expected}};
        if(!selectionHash.isEmpty())proof["selectedImportedHash"]=selectionHash;
        if(compose)proof["compose"]=true;
        requestSourceUnderstandingQueue(queue,true,proof);
        if(compose&&!sourceComposeContinuation.isEmpty()&&!sourceComposeContinuation.contains("child")&&
           (pairedCycle.isEmpty()||normalRoleRecognitionCycleCurrent(pairedCycle)))cancelSourceCompose(false);
    });
    watch->setFuture(QtConcurrent::run([d]{return V::physicalStamps(d);}));
}
void Studio::stopSourceRecognition(){
    safe([&]{
        const auto pid=current.value("id").toString();const auto q=V::currentQueue(db,pid);
        const bool scoped=C::selectedConsent(q.manifest.value("consent").toObject());
        require(q.active&&!q.job.isEmpty()&&(q.job.value("status")=="running"||(scoped&&q.job.value("status")=="queued"))&&
            q.job.value("projectId")==pid&&q.job.value("sourceUnderstandingQueue")==q.key,"识别任务已变化。");
        Diagnostics::record("source_recognition.queue_stop",{{"projectId",Diagnostics::id(current.value("id"))},
            {"jobId",Diagnostics::id(q.job.value("id"))}});
        stopJob(q.job.value("id").toString(),false,true);pump();emit sourceRecognitionChanged();
    });
}
