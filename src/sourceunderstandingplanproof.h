#pragma once
#include "common.h"
#include "core/sourceunderstandingcatalog.h"
#include "core/analysisinput.h"
#include "typedproposalproof.h"
#include "scopeevidence.h"
#include <QUrl>
#include <QFileInfo>
#include <QHash>

class Studio;
// Private host-only run proof. The durable seal can be read after a save,
// but never converts a lost/cold process-local permission into a write.
namespace SourceUnderstandingPlanProof {
namespace C=SourceUnderstandingCatalog;
inline const QString sealSpace="sourceUnderstandingPlan/v1/seal";
// Keep aggregate actual-byte cost fixed as the source count increases.
// These are host pilot limits, not provider/output evidence guarantees.
inline constexpr qsizetype minSources=1,maxSources=8;
inline constexpr qint64 maxTotalSourceBytes=2*C::maxSourceBytes,maxSourceMs=600000;
inline bool boundedSourceCount(qsizetype n){return n>=minSources&&n<=maxSources;}

inline bool enabled(){return qEnvironmentVariableIntValue("ANTCUT_SOURCE_UNDERSTANDING_PLAN_ENABLE")==1;}
inline QJsonObject route(const QJsonObject &saved,const QString &selected){
    if(saved.value("kind")!="api"||saved.value("id").toString().isEmpty()||selected.isEmpty()||selected.size()>128||
       saved.value("authMode")=="official"||!QRegularExpression("^[A-Za-z0-9._:/-]+$").match(selected).hasMatch())return {};
    const QUrl endpoint(saved.value("endpoint").toString());
    if(!endpoint.isValid()||endpoint.host().isEmpty()||!endpoint.userInfo().isEmpty()||endpoint.hasQuery()||endpoint.hasFragment()||
       !QStringList{"","/","/v1","/v1/","/chat/completions","/v1/chat/completions"}.contains(endpoint.path()))return {};
    const bool loop=QStringList{"127.0.0.1","localhost","::1"}.contains(endpoint.host().toLower());
    if(endpoint.scheme()!="https"&&!(loop&&endpoint.scheme()=="http"))return {};
    return {{"version",1},{"kind","api"},{"endpoint",endpoint.toString()},{"model",selected}};
}
// Ordinary Mac entry only. Compare the raw spelling as well as Qt's
// encoded path: URL parsers may normalize percent-escaped unreserved bytes
// before path(FullyEncoded), which would disguise an unreviewed endpoint.
inline QString ordinaryRecognitionDestination(const QString&registered){
#ifndef Q_OS_MAC
    // The ordinary lane requires the Swift helper's per-POST enforcement.
    Q_UNUSED(registered);return {};
#else
    static const QRegularExpression shape(QStringLiteral(R"(^((?:https|http))://([^/?#]+)([^?#]*)\z)"));
    static const QRegularExpression clear(QStringLiteral(R"(^127\.0\.0\.1:[0-9]{1,5}\z)"));
    if(registered.size()>2048||registered!=registered.trimmed())return {};
    for(const auto c:registered)
        if(c.isSpace()||c.category()==QChar::Other_Control||c.category()==QChar::Other_Format)return {};
    const auto m=shape.match(registered);
    if(!m.hasMatch())return {};
    const auto authority=m.captured(2),literal=m.captured(3);
    if(authority.contains('@')||authority.contains('%')||authority.contains(u'\\')||
       !QStringList{"","/","/v1","/v1/","/chat/completions","/v1/chat/completions"}.contains(literal))return {};
    QUrl url(registered,QUrl::StrictMode);
    if(!url.isValid()||url.host().isEmpty()||!url.userInfo().isEmpty()||
       url.hasQuery()||url.hasFragment()||url.port()==0||url.path(QUrl::FullyEncoded)!=literal)return {};
    if(url.scheme()=="http"&&(!clear.match(authority).hasMatch()||url.host()!="127.0.0.1"||url.port()<=0))return {};
    if(url.scheme()!="http"&&url.scheme()!="https")return {};
    url.setPath(literal.startsWith("/v1")?"/v1/chat/completions":"/chat/completions",QUrl::StrictMode);
    return url.isValid()?url.toString(QUrl::FullyEncoded):QString{};
#endif
}
inline QJsonObject recognitionRoute(QJsonObject saved, const QString &selected) {
    if(saved.value("kind")!="api" || saved.value("id").toString().isEmpty() || selected.isEmpty()) return {};
    saved["model"]=selected;
    const QUrl endpoint(saved.value("endpoint").toString());
    if(!endpoint.isValid()||endpoint.host().isEmpty()||!endpoint.userInfo().isEmpty()||
       endpoint.hasQuery()||endpoint.hasFragment()||
       !QStringList{"","/","/v1","/v1/","/chat/completions","/v1/chat/completions"}.contains(endpoint.path()))return {};
    const bool loopback=QStringList{"127.0.0.1","localhost","::1"}.contains(endpoint.host().toLower());
    if(endpoint.scheme()!="https"&&!(loopback&&endpoint.scheme()=="http"))return {};
    const auto configured=saved.value("visionModel").toString();
    const bool selectedVisual=saved.value("visionModels").toArray().contains(selected)||officialVisionModel(saved);
    if(!selectedVisual&&configured.isEmpty()&&!saved.value("vision").toBool())return {};
    const auto model=selectedVisual||configured.isEmpty()?selected:configured;
    if(model.trimmed().isEmpty()||model.size()>128)return {};
    // Registry route metadata only. Never retain/API-key hash the connection.
    return {{"connectionId",saved.value("id")},{"kind","api"},{"endpoint",endpoint.toString()},
        {"selectedModel",selected},{"visionModel",model},{"authMode",saved.value("authMode")}};
}
// Every newly admitted exact collection operation has the same stronger
// recognition requirement, with or without an explicit collection count.
// No change to the established broad/relational visual-only lane.
inline bool requiresCompletedRecognition(const QJsonObject&constraints){
    for(const auto*k:{"importedSourceCount","headTrim","orderPolicy","sourceOrdinals","sourceOrder","relativeSources"})
        if(constraints.contains(k))return true;
    return false;
}
inline bool supportedConstraints(const QJsonObject&constraints,bool recognizedWhole){
    QSet<QString> allowed{"version","emptyCreativeV2","noExport","noAdditions","excludedLabels","totalDuration","shotCount"};
    if(recognizedWhole)for(const QString&k:QStringList{"shotDuration","sourceDuration","coverage","perSourceCount","requiredSources","importedSourceCount","headTrim","orderPolicy","sourceOrdinals","sourceOrder","relativeSources"})allowed.insert(k);
    const bool descriptive=recognizedWhole&&constraints.value("creativeGoalOnly")==true&&
        constraints.value("semanticReview")==true&&!constraints.value("observableProperty").toString().isEmpty();
    if(descriptive)for(const QString&k:QStringList{"creativeGoalOnly","semanticReview","observableProperty"})allowed.insert(k);
    for(auto it=constraints.constBegin();it!=constraints.constEnd();++it)if(!allowed.contains(it.key()))return false;
    return true;
}
inline QJsonObject ownerCertificate(const QJsonObject&owner,const QJsonObject&proof,
                                    const QJsonObject&connection,const QString&selected){
    if(!enabled()||proof.value("constraints").toObject().value("emptyCreativeV2")!=true||
       proof.value("constraints").toObject().value("noExport")!=true||
       proof.value("sourcePolicy")!="current_imported"||proof.value("available")!=true||
       !proof.value("sources").isObject()||proof.value("sources").toObject().isEmpty()||
       owner.value("id")!=proof.value("turnId")||
       owner.value("connectionId")!=connection.value("id")||owner.value("requestedModel")!=selected)return {};
    if(!supportedConstraints(proof.value("constraints").toObject(),(owner.contains("recognizedWholeVisualAtSend")||owner.contains("recognizedCreativeOwner"))))return {};
    auto r=route(connection,selected);if(r.isEmpty())return {};
    if(owner.contains("recognizedCreativeOwner")&&owner.value("recognizedCreativeOwner").toObject().value("routeHash")!=C::hash(r))return {};
    return {{"version",1},{"owner",owner.value("id")},{"project",proof.value("projectId")},{"ownerHash",proof.value("ownerHash")},
        {"wholeProofHash",ScopeEvidence::snapshotHash(proof)},{"connectionId",connection.value("id")},{"route",r}};
}
// Owner text is independently authorized speech, but this first
// provider route must not carry actual filenames, project labels or
// private native references verbatim. Avoid treating ordinary short
// colour/noun words as filenames merely because a local label shares them.
inline bool labelInPrompt(const QString&text,QString label){
    label=label.normalized(QString::NormalizationForm_C).trimmed();
    if(label.isEmpty())return false;
    static const QRegularExpression filename(QStringLiteral(R"rx(\.[A-Za-z0-9]{1,8}$)rx"));
    static const QRegularExpression distinctive(QStringLiteral(R"rx([0-9_-])rx"));
    if(filename.match(label).hasMatch()||label.size()>=8||distinctive.match(label).hasMatch())
        return text.contains(label,Qt::CaseInsensitive);
    // Short ordinary labels (e.g. 红, blue) become private only when
    // explicitly referred to as a literal label/locator, not as prose.
    const auto literal=QRegularExpression::escape(label);
    const QRegularExpression quoted(QStringLiteral(R"rx([「『“"'])rx")+literal+QStringLiteral(R"rx([」』”"'])rx"),
        QRegularExpression::CaseInsensitiveOption);
    const QRegularExpression named(QStringLiteral(R"rx((?:素材|原片|视频|文件|项目|工程|草稿)(?:名称为|名字是|名为|叫做|叫)[\s：:]*)rx")+
        literal+QStringLiteral(R"rx((?=$|[\s，。！？、；：,.;!?]))rx"),QRegularExpression::CaseInsensitiveOption);
    return quoted.match(text).hasMatch()||named.match(text).hasMatch();
}
inline bool privatePrompt(const QString&raw,const QJsonObject&doc,const QJsonObject&bindings={}){
    const auto text=raw.normalized(QString::NormalizationForm_C);
    if(labelInPrompt(text,doc.value("name").toString()))return true;
    const auto hard=[&](const QString&value){
        if(value.isEmpty())return false;
        return value.size()>=8?text.contains(value.normalized(QString::NormalizationForm_C),Qt::CaseInsensitive):
            labelInPrompt(text,value);
    };
    if(hard(doc.value("id").toString()))return true;
    // Include omitted rows in name protection but never read their bytes,
    // stored observations, paths beyond lexical metadata or other projects.
    for(auto v:doc.value("assets").toArray()){
        const auto row=v.toObject();const auto path=row.value("path").toString();
        for(const auto&label:{row.value("name").toString(),row.value("fileName").toString(),
                QFileInfo(path).fileName(),QFileInfo(path).completeBaseName()})
            if(labelInPrompt(text,label))return true;
        for(const auto&value:{path,row.value("id").toString(),row.value("contentId").toString()})
            if(hard(value))return true;
    }
    for(auto it=bindings.constBegin();it!=bindings.constEnd();++it){
        const auto row=it.value().toObject();
        for(const auto *key:{"receipt","rawRef","chunk","catalog","digest","config","rowHash"})
            if(hard(row.value(key).toString()))return true;
    }
    return false;
}
// Durable dual index only reserves the independent native route on recovery.
// It never reconstructs the process-local one-shot lease.
inline const QString ordinarySubmitSpace="ordinaryWholeSubmission/v1";
inline bool ordinaryMarked(const Store&db,const QJsonObject&j){
    const auto pid=j.value("scope").toString(),mid=j.value("messageId").toString(),id=j.value("id").toString();
    if(j.contains("ordinaryWholeSubmissionConsent")||j.value("recognizedCreativeOwner").toObject().value("mode")=="ordinary_whole_v1"||
       (!id.isEmpty()&&!db.get(ordinarySubmitSpace,"job/"+id).isEmpty())||
       (!mid.isEmpty()&&!db.get(ordinarySubmitSpace,"owner/"+mid).isEmpty()))return true;
    if(pid.isEmpty()||mid.isEmpty())return false;
    const auto owner=db.get("chat/"+pid,mid);
    return owner.contains("ordinaryWholeSubmissionConsent")||
        owner.value("recognizedCreativeOwner").toObject().value("mode")=="ordinary_whole_v1";
}
inline QJsonObject ordinaryLatch(const QJsonObject&j,const QJsonObject&owner){
    // Recheck competing durable authority on every live proof, including
    // asynchronous provider callbacks and the native commit transaction,
    // not just the initial worker routing decision.
    for(const auto&key:QStringList{"legacyCompoundOwnerGrant","standardCompoundAtSend","roleSkeletonAuthority",
        "roleSkeletonDestination","roleSkeletonAccepted","roleCompositionV2OwnerGrant","mixedCompositionVersion","directMixedOwnerProof",
        "standardConsultationAtSend","standardSingleEditAtSend","finiteTimingAtSend","finiteArtifactAtSend",
        "currentTimelineEvidenceAtSend","recognizedMaterialReadAtSend","sourceUnderstandingQueue","manualSourceUnderstanding",
        "longSourceNativeVersion","scopeAtSend","typedIntentKey","creativeIntentKey","sourceComposeContinuationVersion",
        "recognizedWholeVisualAtSend","localProjectAtSend","retryBinding","sourceUnderstandingMultiRoleGrant",
        "sourceUnderstandingMultiRoleCommitGrant","sourceUnderstandingMultiRoleRoute"})
        if(j.contains(key)||owner.contains(key))return {};
    const auto cert=j.value("recognizedCreativeOwner").toObject(),consent=j.value("ordinaryWholeSubmissionConsent").toObject();
    if(cert.value("mode")!="ordinary_whole_v1"||cert.value("state")!="native_submitted"||cert.value("writeAuthority")!=true||
       consent.isEmpty()||owner.value("ordinaryWholeSubmissionConsent")!=consent||owner.value("recognizedCreativeOwner")!=cert||
       cert.value("consentHash")!=ScopeEvidence::snapshotHash(consent)||j.value("projectId")!=cert.value("project")||
       j.value("messageId")!=cert.value("owner")||owner.value("id")!=cert.value("owner")||j.value("id").toString().isEmpty())return {};
    return {{"version",1},{"project",j.value("projectId")},{"job",j.value("id")},{"owner",owner.value("id")},
        {"certificateHash",ScopeEvidence::snapshotHash(cert)},{"consentHash",cert.value("consentHash")}};
}
inline bool ordinaryCurrent(const Store&db,const QJsonObject&j,const QJsonObject&owner){
    if(!ordinaryMarked(db,j))return true;
    const auto latch=ordinaryLatch(j,owner);
    return !latch.isEmpty()&&db.get(ordinarySubmitSpace,"job/"+j.value("id").toString())==latch&&
        db.get(ordinarySubmitSpace,"owner/"+j.value("messageId").toString())==latch;
}
inline bool marked(const Store&db,const QJsonObject&j){
    if(ordinaryMarked(db,j))return true;
    if(j.contains("sourceUnderstandingPlanAtSend")||j.contains("sourceUnderstandingPlanSeal")||j.contains("recognizedCreativeOwner")||j.contains("recognizedCreativeSelectionHash"))return true;
    const auto pid=j.value("scope").toString(),mid=j.value("messageId").toString(),id=j.value("id").toString();
    return (!id.isEmpty()&&!db.get(sealSpace,id).isEmpty())||
        (!pid.isEmpty()&&!mid.isEmpty()&&(db.get("chat/"+pid,mid).contains("sourceUnderstandingPlanAtSend")||
          db.get("chat/"+pid,mid).contains("recognizedCreativeOwner")));
}
inline bool ownerCurrent(const Store&db,const QJsonObject&j,const QJsonObject&proof){
    const auto pid=j.value("projectId").toString(),mid=j.value("messageId").toString(),cid=j.value("connectionId").toString();
    const auto owner=db.get("chat/"+pid,mid);
    const auto cert=j.value("sourceUnderstandingPlanAtSend").toObject();
    const auto selected=j.value("requestedModel").toString();
    return enabled()&&ordinaryCurrent(db,j,owner)&&!cert.isEmpty()&&j.value("scope")==pid&&owner.value("id")==mid&&owner.value("role")=="user"&&
        owner.value("sourceUnderstandingPlanAtSend")==cert&&owner.value("text")==j.value("prompt")&&
        owner.value("recognizedCreativeOwner")==j.value("recognizedCreativeOwner")&&
        owner.value("connectionId")==cid&&owner.value("requestedModel")==selected&&
        cert==ownerCertificate(owner,proof,db.get("connections",cid),selected)&&
        !j.value("analysisOnly").toBool()&&!j.value("adviceOnly").toBool()&&!j.value("wantsExport").toBool()&&
        !j.value("manager").toBool()&&!j.value("batch").toBool()&&j.value("requiresTimelineEdit")==true&&
        j.value("guides").toArray().isEmpty()&&j.value("handling").toArray().isEmpty()&&j.value("acceptedGuides").toArray().isEmpty()&&
        j.value("sourcePaths").toArray().isEmpty()&&j.value("attachments").toArray().isEmpty();
}
inline QJsonObject descriptors(const QJsonObject&proof,const QJsonObject&doc,QString*unsupported=nullptr){
    if(unsupported)unsupported->clear();
    const auto refuse=[unsupported](const QString &why){if(unsupported)*unsupported=why;return QJsonObject{};};
    const auto sources=proof.value("sources").toObject(),digests=proof.value("emptyCreativeSourceDigests").toObject();
    if(sources.keys()!=digests.keys()||doc.value("id")!=proof.value("projectId"))return {};
    if(!boundedSourceCount(sources.size()))return refuse("请选择1至8个视频。");
    QJsonObject out;qint64 total=0;
    for(auto it=sources.constBegin();it!=sources.constEnd();++it){
        const auto aid=it.key();const auto row=C::assetRow(doc,aid),src=it.value().toObject();
        const auto path=row.value("path").toString(),signature=src.value("signature").toString(),digest=digests.value(aid).toString();
        const auto size=QFileInfo(path).size();const auto stamp=ProposalSourceProof::nativeFileStamp(path);
        const auto duration=row.value("durationMs").toInteger(-1);
        const QJsonArray full{C::span({0,duration})};
        if(!row.isEmpty()&&row.value("kind")!="video")return refuse("当前仅支持视频素材。");
        if(row.isEmpty()||row.value("contentId")!=digest||src.value("path")!=path||
           !C::fingerprint(digest)||signature.isEmpty()||analysisFileSignature(path)!=signature||stamp.isEmpty()||
           duration<=0||src.value("ranges")!=full||src.value("available")!=true||size<=0)return {};
        if(duration>maxSourceMs)return refuse("当前仅支持10分钟内视频。");
        if(size>C::maxSourceBytes||total>maxTotalSourceBytes-size)return refuse("素材总量超出范围。");
        total+=size;
        out[aid]=QJsonObject{{"path",path},{"signature",signature},{"sha256",digest},{"bytes",size},{"objectStamp",stamp}};
    }
    return out;
}
struct Run {
    QString id,project,owner,composeQueue;
    quint64 epoch=0;
    QJsonObject initial,proof,certificate,descriptors,held,seal;
    // Process-local effective connection identity, including any resolved
    // credential only in RAM. Never serialize, hash, log, or persist.
    QJsonObject semanticConnectionMemory;
    QHash<QString,std::shared_ptr<ProposalSourceProof::LiveFile>> files;
    std::shared_ptr<ProposalSourceProof::Monitor> monitor=std::make_shared<ProposalSourceProof::Monitor>();
    bool sent=false,postchecking=false,postverified=false,semanticReviewSent=false,semanticReviewVerified=false;
    std::function<bool(const QJsonObject&,const QJsonObject&)> verifyResult;
    // Reserved for independently admitted recognized-creative semantic
    // selection. No existing broad/count route sets this callback.
    std::function<QJsonObject(const QJsonObject&,const QString&,const QJsonObject&,
                              const QJsonObject&,const QJsonObject&)> semanticNativeBinding;
    std::function<QJsonObject(const QJsonObject&,const QString&,const QString&)> semanticReviewPayload;
    std::function<bool(Store&,const QJsonObject&,const QString&,const QJsonObject&,const QString&,const QString&,
                       const QJsonObject&,const std::function<bool()>&)> semanticPersistReview;
};
inline QHash<Studio*,QHash<QString,std::shared_ptr<Run>>>&runs(){
    static QHash<Studio*,QHash<QString,std::shared_ptr<Run>>> map;return map;
}
inline std::shared_ptr<Run> get(Studio*s,const QString&id){return runs().value(s).value(id);}
inline void drop(Studio*s,const QString&id){
    auto it=runs().find(s);if(it==runs().end())return;
    auto run=it.value().take(id);if(run)run->monitor->cancelled.store(true);
    if(it.value().isEmpty())runs().erase(it);
}
inline void clear(Studio*s){
    const auto map=runs().take(s);for(const auto&run:map)if(run)run->monitor->cancelled.store(true);
}
inline bool heldCurrent(const Run&r){
    if(r.monitor->cancelled.load()||!boundedSourceCount(r.descriptors.size())||
       r.files.size()!=r.descriptors.size()||r.held.keys()!=r.descriptors.keys())return false;
    for(auto it=r.descriptors.constBegin();it!=r.descriptors.constEnd();++it){
        const auto d=it.value().toObject(),h=r.held.value(it.key()).toObject();
        if(!r.files.contains(it.key())||h.value("ok")!=true||h.value("sha256")!=d.value("sha256")||h.value("signature")!=d.value("signature")||
           h.value("objectStamp")!=d.value("objectStamp")||h.value("bytes")!=d.value("bytes")||
           !ProposalSourceProof::nativeFileCurrent(r.files.value(it.key()),d.value("path").toString(),d.value("objectStamp").toString())||
           analysisFileSignature(d.value("path").toString())!=d.value("signature"))return false;
    }
    return true;
}
// The counted ordinary composition lane requires a completed actual
// recognition owner for the current collection. Recognition destination
// is independently rebound; the editing planner can be a DIFFERENT model.
inline bool recognitionOwnerCurrent(const Store&db,const QString&pid,const QString&aid,const QJsonObject&initial,
                                    const QJsonObject&binding){
    // Legacy C::manifest/state/ownerRow take Store& but use only get().
    // Keep their actual validation instead of copying it into this proof.
    auto& catalog=const_cast<Store&>(db);
    const auto queue=binding.value("recognitionQueue").toString(),mid=binding.value("recognitionOwner").toString();
    const auto m=C::manifest(catalog,queue),state=C::state(catalog,queue),owner=C::ownerRow(catalog,pid,mid);
    if(m.value("consent").toObject().value("mode")!="all_imported"||C::selectedOwnerReserved(db,mid,owner))return false;
    const auto pointer=db.get("sourceRecognitionManager/v1/project",pid),item=C::item(state,aid),asset=C::descriptor(m,aid);
    const auto chunks=item.value("chunks").toArray();
    const auto consent=m.value("consent").toObject(),actualRoute=recognitionRoute(
        db.get("connections",owner.value("connectionId").toString()),owner.value("requestedModel").toString());
    if(!C::fingerprint(queue)||!C::id(mid)||m.value("project")!=pid||state.value("activeOwner")!=mid||
       owner.value("status")!="done"||owner.value("analysisOnly")!=true||owner.value("sourceUnderstandingQueue")!=queue||
       owner.value("sourceUnderstandingBasis")!=C::ownerBasisFor(initial)||
       owner.value("sourceUnderstandingConsent")!=consent||!C::consentValid(consent)||consent.value("remoteVisual")!=true||
       actualRoute.isEmpty()||C::hash(actualRoute)!=consent.value("configurationFingerprint")||
       binding.value("config")!=consent.value("configurationFingerprint")||
       m.value("revision")!=initial.value("revision")||
       pointer.value("project")!=pid||pointer.value("queue")!=queue||
       asset.value("rowHash")!=binding.value("rowHash")||item.value("state")!="complete"||
       item.value("digest")!=binding.value("digest")||item.value("profile")!=binding.value("profile")||
       item.value("catalogKey")!=binding.value("catalog")||chunks.size()!=1||
       chunks.first().toObject().value("receiptId")!=binding.value("receipt"))return false;
    int completed=0;
    for(auto v:db.jobsForMessages({mid})){
        const auto head=v.toObject(),job=db.get("jobs",head.value("id").toString());
        if(job.value("projectId")!=pid||job.value("messageId")!=mid||
           job.value("sourceUnderstandingQueue")!=queue||job.value("analysisOnly")!=true)continue;
        if(job.value("status")!="completed"||job.value("sourceRecognitionOwnerStale")==true)return false;
        ++completed;
    }
    return completed==1;
}
// Re-check private durable receipt/candidate against real current pointers.
// This does not check or grant a live native write; the host must check the
// held objects separately even when the sealed database is self-consistent.
inline bool receiptCurrent(const Store&db,const QString&pid,const QString&aid,const QJsonObject&row,
                           const QJsonObject&binding,const QJsonObject&source){
    const auto profile=binding.value("profile").toObject();const auto digest=binding.value("digest").toString(),
        config=binding.value("config").toString(),key=binding.value("catalog").toString(),
        rid=binding.value("receipt").toString();
    const auto cat=db.get(C::catalogSpace,key);
    if(!SourceUnderstanding::profileValid(profile))return false;
    C::SourcePermit permit{aid,digest,config,profile,1,{}};
    if(C::hash(row)!=binding.value("rowHash")||row.value("contentId")!=digest||!C::fingerprint(config)||
       key!=C::catalogKey(pid,aid,C::hash(row),permit)||!C::catalogMatches(cat,pid,C::hash(row),permit)||
       !C::pointersValid(cat.value("pointers").toArray())||cat.value("pointers").toArray().size()!=1||
       !cat.value("active").toObject().isEmpty())return false;
    const auto ptr=cat.value("pointers").toArray().first().toObject();
    const auto receipt=C::verifiedReceipt(db,rid,cat),plan=receipt.value("plan").toObject();
    const QJsonArray ranges{C::span({0,row.value("durationMs").toInteger(-1)})};
    return !receipt.isEmpty()&&ptr.value("receiptId")==rid&&ptr.value("startMs")==plan.value("startMs")&&
       ptr.value("endMs")==plan.value("endMs")&&binding.value("rawRef")==receipt.value("rawRef")&&
       binding.value("chunk")==receipt.value("chunkId")&&binding.value("ranges")==ranges&&source.value("ranges")==ranges&&
       plan.value("startMs")==0&&plan.value("endMs")==row.value("durationMs");
}
inline QJsonObject durable(const Store&db,const QJsonObject&j,const QJsonObject&proof,const QJsonObject&initial){
    const auto id=j.value("id").toString(),pid=j.value("projectId").toString();
    const auto seal=db.get(sealSpace,id),sourceRows=seal.value("sources").toObject();
    const auto allowed=proof.value("sources").toObject();
    if(j.contains("recognizedCreativeOwner")){
        const auto cert=j.value("recognizedCreativeOwner").toObject();
        if(cert.value("mode")=="ordinary_whole_v1"&&cert.value("receiptBindingsHash")!=C::hash(sourceRows))return {};
        if(!C::fingerprint(j.value("recognizedCreativeSelectionHash").toString())||
           j.value("recognizedCreativeSelectionHash")!=seal.value("recognizedCreativeSelectionHash"))return {};
    }else if(j.contains("recognizedCreativeSelectionHash")||seal.contains("recognizedCreativeSelectionHash"))return {};
    if(!marked(db,j)||!ownerCurrent(db,j,proof)||seal.value("version")!=1||
       seal.value("job")!=id||seal.value("project")!=pid||seal.value("owner")!=j.value("messageId")||
       seal.value("certificate")!=j.value("sourceUnderstandingPlanAtSend")||
       seal.value("initialHash")!=proof.value("emptyCreativeBeforeHash")||
       (initial.value("revision")==proof.value("revision")&&seal.value("initialHash")!=ScopeEvidence::snapshotHash(initial))||
       ScopeEvidence::semanticHash(initial)!=proof.value("semanticHash")||
       seal.value("wholeProofHash")!=ScopeEvidence::snapshotHash(proof)||seal.value("revision")!=proof.value("revision")||
       C::hash(seal)!=j.value("sourceUnderstandingPlanSeal")||!C::fingerprint(seal.value("projectionHash").toString())||
       !C::fingerprint(seal.value("candidateHash").toString())||!C::fingerprint(seal.value("heldHash").toString())||
       seal.value("command").toObject().value("type")!="assembleVideo"||!boundedSourceCount(sourceRows.size())||sourceRows.keys()!=allowed.keys())return {};
    // Edit::replay restores content but intentionally excludes project
    // revision/updatedAt metadata. The native round reconstruction thus
    // carries the current revision even when its semantic content is the
    // exact pre-edit document. Only the original recognition basis copy
    // may be normalized, and only for this exact single active AI write.
    // Never change the actual draft or weaken current write/source proof.
    const bool completedRecognition=requiresCompletedRecognition(proof.value("constraints").toObject());
    auto recognitionBasis=initial;
    if(completedRecognition){
        const auto base=proof.value("revision"),replayed=initial.value("revision");
        if(!C::num(base,0,9007199254740989LL)||!C::num(replayed,0,9007199254740990LL))return {};
        const auto actual=db.get("documents",pid);
        if(replayed==base){
            // A supplied old pre-image is not a post-write proof either.
            // The existing precommit caller already demands these facts.
            if(actual.value("id")!=pid||actual.value("revision")!=base||
               ScopeEvidence::snapshotHash(actual)!=seal.value("initialHash")||
               j.value("savedTimelineEdit").toBool()||db.hasRoundEdits(pid,id))return {};
        }else{
            const auto commands=j.value("commands").toArray();
            if(replayed.toInteger()!=base.toInteger()+1||actual.value("id")!=pid||actual.value("revision")!=replayed||
               !j.value("savedTimelineEdit").toBool()||j.value("index")!=1||
               !db.hasSingleActiveAIRoundEdit(pid,id)||commands.size()!=1)return {};
            const auto command=commands.first().toObject();const auto stepId=command.value("stepId").toString();
            if(stepId.isEmpty()||without(command,{"stepId"})!=seal.value("command"))return {};
            const auto step=id+"/"+stepId;const auto receipt=db.get("wholeStyleWriteReceipts",step);
            if(receipt.value("version")!=1||receipt.value("projectId")!=pid||receipt.value("jobId")!=id||
               receipt.value("index")!=0||receipt.value("proofHash")!=seal.value("wholeProofHash")||
               receipt.value("commandHash")!=ScopeEvidence::snapshotHash(seal.value("command").toObject())||
               receipt.value("beforeRevision")!=base||receipt.value("afterRevision")!=replayed||
               receipt.value("beforeHash")!=seal.value("initialHash")||receipt.value("afterHash")!=ScopeEvidence::snapshotHash(actual)||
               receipt.value("sourceUnderstandingPlanSeal")!=j.value("sourceUnderstandingPlanSeal")||
               !db.applied(step)||!db.applied("delta/"+pid+"/"+step))return {};
            const auto history=db.history(pid,2,false),entries=db.undoEntries(pid,false,true);
            if(history.isEmpty()||entries.size()!=1)return {};
            const auto head=history.first().toObject(),entry=entries.first().toObject();
            if(head.value("roundId")!=id||head.value("actor")!="AI"||head.value("undone")!=false||
               !C::num(head.value("seq"),1,9007199254740990LL)||entry.value("seq")!=head.value("seq")||
               (history.size()==1?QJsonValue(0):history.at(1).toObject().value("seq"))!=proof.value("historyHead"))return {};
            const auto patch=entry.value("patch").toArray();auto reconstructed=actual;
            if(patch.isEmpty()||Edit::replay(reconstructed,patch,true)!=0||
               ScopeEvidence::semanticHash(reconstructed)!=proof.value("semanticHash")||
               ScopeEvidence::snapshotHash(reconstructed)!=ScopeEvidence::snapshotHash(initial))return {};
            recognitionBasis["revision"]=base;
        }
    }
    QJsonArray expected;QJsonObject ranges;
    for(auto it=sourceRows.constBegin();it!=sourceRows.constEnd();++it){
        const auto aid=it.key();const auto row=C::assetRow(initial,aid),binding=it.value().toObject(),src=allowed.value(aid).toObject();
        if(!receiptCurrent(db,pid,aid,row,binding,src))return {};
        if(completedRecognition&&!recognitionOwnerCurrent(db,pid,aid,recognitionBasis,binding))return {};
        expected.append(QJsonObject{{"assetId",aid},{"ref",binding.value("rawRef")},{"contentId",binding.value("digest")},
            {"sourceRanges",binding.value("ranges")},{"signature",src.value("signature")},{"path",src.value("path")},{"cached",true}});
        ranges[aid]=binding.value("ranges");
    }
    if(j.value("analysis")!=expected||j.value("analysisRanges")!=ranges)return {};
    const auto commands=j.value("commands").toArray();
    if(!commands.isEmpty()&&(commands.size()!=1||without(commands.first().toObject(),{"stepId"})!=seal.value("command")))return {};
    return seal;
}
}
