#pragma once
#include "normaldraftintentproposal.h"
#include "normaldraftrolepaired.h"
#include "rolecompositionuniverse.h"
#include "sourceunderstandingrecognitionview.h"

// Native-only bridge after separate user confirmation and recognition.
// It compiles only an already confirmed private basis into the existing
// RoleUniverse v2 private input. No Store mutation, provider call, grant,
// persisted resume or edit. A real host owns immutable RAM confirmation,
// monotonic owner/epoch/route/credential and cancellation latches.
namespace NormalDraftRoleAuthority {
namespace A=NormalDraftIntentProposal;
namespace W=NormalDraftIntentWire;
namespace S=RoleCompositionSkeleton;
namespace U=SourceUnderstandingMultiRoleDiscovery::RoleUniverse;
namespace R=RoleCompositionPlan;
namespace C=SourceUnderstandingCatalog;
namespace V=SourceRecognitionView;
using Current=std::function<bool(const QJsonObject&,const QJsonObject&,const QJsonObject&,const QJsonObject&)>;
inline bool live(const Current&fn,const QJsonObject&basis,const QJsonObject&resolution,
                 const QJsonObject&owner,const QJsonObject&job){
    try{return fn&&fn(basis,resolution,owner,job);}catch(...){return false;}
}
// Only fixed or explicit voice-end clocks and an owner-confirmed bounded
// slot policy. Other interpretation goals need a later supported contract;
// they cannot be silently weakened. Resolution is a second LOCAL approval
// binding, even when no second UI question is necessary.
namespace detail {
inline QJsonObject checkedCompile(Store&db,const QJsonObject&basis,const QJsonObject&resolution,
                           const QJsonObject&config,quint64 epoch,const Current&current,
                           const NormalDraftRolePaired::Run*pair,const NormalDraftRoleHandoff::Current&machine){
    if(!S::optionalRolesEnabled()||!U::enabled()||
       !W::W::keys(basis,{"version","state","project","owner","job","revision","beforeHash","ownerHash","scopePolicy","selected",
        "scopeHash","routeHash","candidateHash","candidate","aliases","writeAuthority","sourceEvidence","recognitionRequired"})||
       basis.value("version")!=2||basis.value("state")!="confirmed_intent_only"||basis.value("writeAuthority")!=false||
       basis.value("sourceEvidence")!="not_qualified"||basis.value("recognitionRequired")!=true||
       basis.value("scopePolicy")!="whole_imported")return {};
    const auto pid=basis.value("project").toString(),mid=basis.value("owner").toString(),jid=basis.value("job").toString();
    const auto revision=basis.value("revision").toInteger(-1);
    if(!C::id(pid)||!C::id(mid)||!C::id(jid)||mid==jid||revision<0)return {};
    const auto doc=C::actualDocument(db,pid,revision),owner=C::ownerRow(db,pid,mid),job=db.get("jobs",jid);
    const auto text=owner.value("text").toString(),cid=job.value("connectionId").toString(),model=job.value("requestedModel").toString();
    // The historical latch stays a universal veto for the old standalone
    // compiler. ONLY an actual resolved process-local Run may pass these two
    // otherwise exclusive markers; reject a null/orphan private mirror too.
    if(pair){
        if(!pair->matches(db,basis,resolution,owner,job,machine))return {};
    }else if(OwnerAuthorityExclusive::any(job,owner,{A::P::claimKey,NormalDraftRoleHandoff::lineageKey,"sourceComposeContinuationVersion"})||
             !db.get(A::P::space,"job/"+jid).isEmpty()||!db.get(A::P::space,"owner/"+mid).isEmpty()||
             !db.get(NormalDraftRoleHandoff::space,jid).isEmpty()||!db.get(NormalDraftRolePaired::childSpace,jid).isEmpty())return {};
    if(doc.isEmpty()||!SourceUnderstandingPlan::emptyDraft(doc)||ScopeEvidence::snapshotHash(doc)!=basis.value("beforeHash")||
       owner.value("id")!=mid||owner.value("role")!="user"||owner.value("status")!="done"||
       owner.value(A::marker)!=basis||job.value(A::marker)!=basis||job.value("id")!=jid||
       job.value("scope")!=pid||job.value("projectId")!=pid||job.value("messageId")!=mid||
       job.value("prompt")!=text||ScopeEvidence::promptHash(text)!=basis.value("ownerHash")||
       job.value("status")!="awaiting_input"||job.value("stage")!="await_recognition"||
       job.value("authorityMode")!="normal_draft_intent_v2"||
       job.value("requiresTimelineEdit")!=true||job.value("analysisOnly")==true||job.value("adviceOnly")==true||
       job.value("wantsExport")==true||!SourceUnderstandingPlan::optionalEmptyArray(job.value("commands"))||
       !SourceUnderstandingPlan::optionalEmptyArray(job.value("attachments"))||!SourceUnderstandingPlan::optionalEmptyArray(owner.value("attachments"))||
       !SourceUnderstandingPlan::optionalEmptyArray(job.value("sourcePaths"))||!SourceUnderstandingPlan::optionalEmptyArray(owner.value("sourcePaths"))||
       owner.value("connectionId")!=cid||owner.value("requestedModel")!=model||
       owner.value("ownerProjectRoute")!=job.value("ownerProjectRoute")||!ProjectRoute::jobValid(db,job)||
       OwnerAuthorityExclusive::family(job,owner)!=OwnerAuthorityExclusive::Family::None||
       OwnerAuthorityExclusive::any(job,owner,{"sourceUnderstandingQueue","typedIntentKey","creativeIntentKey",
           "retryBinding","finiteTimingAtSend","finiteArtifactAtSend","scopeAtSend","recognizedCreativeOwner",
           "ordinaryWholeSubmissionConsent","providerWholeScopeAtSend","sourceUnderstandingPlanAtSend",
           "currentTimelineEvidenceAtSend","recognizedMaterialReadAtSend","standardConsultationAtSend","legacyCompoundOwnerGrant",
           "standardCompoundAtSend","sourceUnderstandingMultiRoleGrant","sourceUnderstandingMultiRoleCommitGrant",
           "roleSkeletonAuthority","roleSkeletonAccepted","roleCompositionV2OwnerGrant","mixedCompositionVersion","directMixedOwnerProof",
           "homeChildBasis","homePrivateStageV2","reviewRevision","exportDocument","planFeedback","sourceClock16Receipt"})||
       db.hasRoundEdits(pid,jid)||db.get("paused",pid).value("value")==true||!live(current,basis,resolution,owner,job))return {};
    for(auto k:{"manager","batch","manualTechnical","exportOnly","exportOnlyIntent","savedTimelineEdit","verifiedEditing",
                "timelineRebuild","checkingCompletion","nameFromContent","sourceStudy","manualContinuation","analysisOnly","adviceOnly","wantsExport"}){
        if(!SourceUnderstandingPlan::falseOrUnset(job.value(k))||!SourceUnderstandingPlan::falseOrUnset(owner.value(k)))return {};
    }
    for(auto k:{"guides","handling","acceptedGuides","commands","attachments","sourcePaths","verifiedSteps"})
        if(!SourceUnderstandingPlan::optionalEmptyArray(job.value(k))||!SourceUnderstandingPlan::optionalEmptyArray(owner.value(k)))return {};
    // Do not inherit the permissive legacy ProjectRoute fallback for a
    // missing proof or manager/export child. This exact ordinary role
    // bridge requires the actual original project/turn certificate.
    const auto routeDecision=ProjectRoute::resolve(text,pid,db.list("projects"));
    if(routeDecision.state!=ProjectRoute::State::Active||routeDecision.target!=pid||routeDecision.effective!=text||
       !routeDecision.contextOperands.isEmpty()||owner.contains("projectRouteRawText")||job.contains("projectRouteRawText"))return {};
    const auto projectCertificate=ProjectRoute::certificate(routeDecision,pid,mid,text,doc);
    if(projectCertificate.isEmpty()||owner.value("ownerProjectRoute")!=projectCertificate||
       job.value("ownerProjectRoute")!=projectCertificate||!ProjectRoute::messageValid(db,pid,owner,true))return {};
    for(auto v:db.activeJobHeads()){
        const auto head=v.toObject();
        if(head.value("id")!=jid&&(head.value("scope")==pid||head.value("projectId")==pid))return {};
    }
    for(auto v:db.activeMessages(pid)){
        const auto row=v.toObject();if(row.value("id")!=mid)return {};
    }
    const auto cfg=A::P::transport(config);
    const auto route=U::destination(db.get("connections",cid),model);
    auto registry=db.get("connections",cid);
    if(pair)registry["model"]=model; // only the same project-selected model A froze.
    if(cfg.isEmpty()||route.isEmpty()||cfg.value("model")!=model||
       A::P::transport(registry)!=cfg||ScopeEvidence::snapshotHash(cfg)!=basis.value("routeHash"))return {};
    const auto selected=basis.value("selected").toArray();
    const auto aliases=basis.value("aliases").toObject(),candidate=basis.value("candidate").toObject();
    if(!basis.value("selected").isArray()||!basis.value("aliases").isObject()||!basis.value("candidate").isObject()||
       selected.isEmpty()||selected.size()>W::W::maxSources||selected.size()!=aliases.size()||
       ScopeEvidence::snapshotHash(QJsonObject{{"selected",selected}})!=basis.value("scopeHash")||
       ScopeEvidence::snapshotHash(candidate)!=basis.value("candidateHash")||candidate.value("kind")!="draft")return {};
    QHash<QString,QJsonObject> rows;QSet<QString> imported,chosen,aliasIds,used;
    for(auto v:doc.value("assets").toArray()){
        const auto row=v.toObject();const auto id=row.value("id").toString();
        if(!C::id(id)||rows.contains(id))return {};
        rows[id]=row;if(Edit::isImportedAsset(row))imported.insert(id);
    }
    for(auto v:selected){
        const auto id=v.toString();const auto row=rows.value(id);const auto kind=row.value("kind").toString();
        if(!v.isString()||chosen.contains(id)||!imported.contains(id)||
           !QStringList{"video","audio","subtitle"}.contains(kind)||!S::optionalImportedRow(row,kind))return {};
        chosen.insert(id);
    }
    if(chosen!=imported)return {};
    W::Shape shape;shape.turn=candidate.value("turn").toString();
    if(!W::W::alias(shape.turn,u'T'))return {};
    for(auto it=aliases.constBegin();it!=aliases.constEnd();++it){
        const auto id=it.value().toString(),kind=rows.value(id).value("kind").toString();
        if(!W::W::alias(it.key(),u'S')||!it.value().isString()||!chosen.contains(id)||aliasIds.contains(id))return {};
        aliasIds.insert(id);shape.kinds[it.key()]=kind;
        shape.durations[it.key()]=kind=="subtitle"?0:R::integer(rows.value(id).value("durationMs"),1,R::maxMediaMs);
        if(kind!="subtitle"&&shape.durations.value(it.key())<=0)return {};
    }
    if(aliasIds!=chosen||!W::candidate(shape,candidate))return {};
    const auto use=[&](const QJsonValue&v,const QString&kind){
        const auto id=aliases.value(v.toString()).toString();
        if(shape.kinds.value(v.toString())!=kind||!chosen.contains(id)||used.contains(id))return QString{};
        used.insert(id);return id;
    };
    QJsonObject videos;QJsonArray pictures,audio,captions;
    for(auto v:candidate.value("picture").toObject().value("sources").toArray()){
        const auto id=use(v,"video");if(id.isEmpty())return {};
        pictures.append(id);videos[id]=QJsonArray{QJsonObject{{"startMs",0},{"endMs",rows.value(id).value("durationMs")}}};
    }
    qint64 voiceMs=-1;bool music=false;
    for(auto role:QStringList{"voice","music"}){
        const auto r=candidate.value(role).toObject();
        if(r.value("state")=="none")continue;
        if(r.value("state")!="use"||r.value("placement")!="whole_at_zero")return {};
        const auto id=use(r.value("source"),"audio");if(id.isEmpty())return {};
        const auto n=rows.value(id).value("durationMs").toInteger(-1);
        if(role=="voice")voiceMs=n;else music=true;
        audio.append(QJsonObject{{"assetId",id},{"purpose",role},{"track",role=="voice"?QStringLiteral("voice"):QStringLiteral("audio")},
            {"timelineStartMs",0},{"sourceInMs",0},{"durationMs",n},{"gain",r.value("gainBp").toInteger(-1)/10000.}});
    }
    const auto cap=candidate.value("captions").toObject();
    if(cap.value("state")=="use"){
        const auto id=use(cap.value("source"),"subtitle");
        if(id.isEmpty()||cap.value("placement")!="authored_clock_at_zero")return {};
        captions.append(QJsonObject{{"assetId",id},{"timelineOffsetMs",0},{"preserveAll",true}});
    }else if(cap.value("state")!="none")return {};
    // Existing recognizer is ALL imported. Do not narrow or expand it by
    // silently identifying an unused candidate role as part of consent.
    if(used!=chosen)return {};
    const auto descriptors=V::descriptors(doc);
    QSet<QString> recognizedIds;for(const auto&id:descriptors.keys())recognizedIds.insert(id);
    if(recognizedIds!=chosen)return {};
    // Explicit independently host-approved resolution, tied to candidate;
    // numbers in candidate alone do not confer permission.
    if(!W::W::keys(resolution,{"candidateHash","epoch","total","minSlots","maxSlots","goal","taste","recognition"})||
       resolution.value("candidateHash")!=basis.value("candidateHash")||
       resolution.value("epoch")!=QString::number(epoch))return {};
    const auto total=resolution.value("total").toObject(),duration=candidate.value("duration").toObject();
    qint64 totalMs=-1;
    if(R::keys(total,{"mode","ms"})&&total.value("mode")=="fixed")totalMs=R::integer(total.value("ms"),250,W::maxTimelineMs);
    else if(R::keys(total,{"mode"})&&total.value("mode")=="voice_end"&&voiceMs>0)totalMs=voiceMs;
    if(totalMs<=0||totalMs>W::maxTimelineMs)return {};
    if(duration.value("mode")=="fixed"&&(total.value("mode")!="fixed"||totalMs!=duration.value("minMs")))return {};
    if(duration.value("mode")=="voice_end"&&total.value("mode")!="voice_end")return {};
    if(duration.value("mode")=="range"&&(totalMs<duration.value("minMs").toInteger()||totalMs>duration.value("maxMs").toInteger()))return {};
    if(!QStringList{"fixed","range","voice_end","delegated"}.contains(duration.value("mode").toString()))return {};
    const auto min=R::integer(resolution.value("minSlots"),1,S::maxDelegatedSlots),max=R::integer(resolution.value("maxSlots"),1,S::maxDelegatedSlots);
    const auto goal=resolution.value("goal").toString(),taste=resolution.value("taste").toString();
    if(min<1||max<min||totalMs<min*S::minDelegatedSegmentMs||!S::delegatedGoal(resolution.value("goal"))||
       !resolution.value("taste").isString()||!S::tasteKinds.contains(taste))return {};
    const auto intent=candidate.value("goal").toObject();
    if(intent.value("pace")!="delegated"&&intent.value("pace")!=taste)return {};
    const auto purpose=intent.value("purpose").toString(),priority=intent.value("visualPriority").toString();
    const QHash<QString,QString> priorities{{"movement","prioritize visible movement"},{"wide","prioritize visible wide environments"},
        {"detail","prioritize visible close details"},{"people","prioritize visible human activities"},
        {"scene_contrast","prioritize contrasting scenes"},{"coherence","prefer coherent visual sequence"}};
    // Closed first tranche: unsupported story/highlights optimization is not
    // silently relabeled. Display a precise unsupported/clarification state.
    if(purpose!="coherent_sequence"&&purpose!="visual_contrast")return {};
    if(priority!="delegated"&&priorities.value(priority)!=goal)return {};
    if(purpose=="visual_contrast"&&goal!="prioritize contrasting scenes")return {};
    if(purpose=="coherent_sequence"&&(priority=="delegated"||priority=="coherence")&&goal!="prefer coherent visual sequence")return {};
    // Actual completed recognition graph and exact native queue identity:
    // host still must run RoleUniverse freeze/verifyAsync/qualified, which
    // independently qualifies producer bytes, receipt and lease.
    const auto q=V::currentQueue(db,pid);const auto consent=q.manifest.value("consent").toObject();
    const auto recognitionOwner=q.owner.value("id").toString();
    const auto recognition=resolution.value("recognition").toObject();
    if(!W::W::keys(recognition,{"queue","owner","job","consentHash","generation"})||
       recognition.value("queue")!=q.key||recognition.value("owner")!=recognitionOwner||
       recognition.value("job")!=q.job.value("id")||recognition.value("consentHash")!=C::hash(consent)||
       recognition.value("generation")!=q.state.value("generation")||
       !S::integer(recognition.value("generation"),1,2147483647)||
       recognitionOwner==mid||q.job.value("id")==jid)return {};
    if(!C::fingerprint(q.key)||q.active||q.manifest.value("project")!=pid||q.job.value("status")!="completed"||
       q.job.value("sourceRecognitionOwnerStale")==true||q.owner.value("status")!="done"||
       q.job.value("sourceUnderstandingQueue")!=q.key||q.job.value("messageId")!=recognitionOwner||
       q.job.value("projectId")!=pid||q.job.value("analysisOnly")!=true||
       q.owner.value("sourceRecognitionUiVersion")!=1||q.owner.value("sourceUnderstandingBasis")!=C::ownerBasisFor(doc)||
       q.owner.value("sourceUnderstandingConsent")!=consent||!C::consentValid(consent)||
       q.state.value("activeOwner")!=recognitionOwner||
       !C::manifestCurrent(db,q.manifest,{pid,recognitionOwner,revision,consent,[&]{return live(current,basis,resolution,owner,job);}})||
       V::frozenSources(db,pid,recognitionOwner).isEmpty())return {};
    const auto manifest=q.manifest.value("assets").toObject();
    QSet<QString> manifestIds;for(const auto&id:manifest.keys())manifestIds.insert(id);
    if(manifestIds!=chosen)return {};
    for(const auto&id:chosen){
        const auto item=C::item(q.state,id);const auto state=item.value("state").toString();
        if((state!="complete"&&state!="partial")||item.contains("localBinding"))return {};
    }
    QJsonArray slotRows;for(qint64 i=0;i<max;++i)slotRows.append(QJsonObject{{"assets",pictures}});
    QJsonObject result{{"version",S::optionalRoleAuthorityVersion},{"project",pid},{"owner",mid},{"job",jid},{"epoch",QString::number(epoch)},
        {"revision",revision},{"beforeHash",basis.value("beforeHash")},{"ownerHash",basis.value("ownerHash")},{"queue",q.key},
        {"queueGeneration",q.state.value("generation")},{"routeHash",SourceUnderstanding::hash(route)},
        {"total",total},{"audio",audio},{"captions",captions},{"slots",slotRows},{"videos",videos},
        {"canvas",QJsonObject{{"width",doc.value("width")},{"height",doc.value("height")},{"fps",doc.value("fps")},{"resizeDimensions",false},{"fixFPS",false}}},
        {"protections",QJsonObject{{"preserveSourceAudio",true},{"noGenerated",true},{"noMusic",!music},{"noExport",true}}},
        {"goal",goal},{"taste",taste},{"slotPolicy",QJsonObject{{"min",min},{"max",max},{"minDurationMs",S::minDelegatedSegmentMs}}}};
    if(!U::inspect(result,doc).valid()||!live(current,basis,resolution,owner,job)||db.get("documents",pid)!=doc||
       C::ownerRow(db,pid,mid)!=owner||db.get("jobs",jid)!=job)return {};
    const auto currentQueue=V::currentQueue(db,pid);
    if(currentQueue.key!=q.key||currentQueue.manifest!=q.manifest||currentQueue.owner!=q.owner||
       currentQueue.job!=q.job||currentQueue.state!=q.state||currentQueue.active!=q.active||
       !live(current,basis,resolution,owner,job))return {};
    return result;
}
} // namespace detail
inline QJsonObject compile(Store&db,const QJsonObject&basis,const QJsonObject&resolution,
        const QJsonObject&config,quint64 epoch,const Current&current){
    return detail::checkedCompile(db,basis,resolution,config,epoch,current,nullptr,{});
}
inline QJsonObject compilePaired(Store&db,NormalDraftRolePaired::Run&pair,const QJsonObject&completed,
        const QJsonObject&config,quint64 epoch,const NormalDraftRoleHandoff::Current&machine){
    // No external candidate, role, scope, basis, destination or resolution
    // argument: only the exact native terminal callback can consume the pair.
    const auto resolution=pair.resolution(db,completed,machine);
    if(resolution.isEmpty())return {};
    const auto basis=pair.envelope().value("normalBasis").toObject();
    return detail::checkedCompile(db,basis,resolution,config,epoch,
        [&](const auto&b,const auto&r,const auto&o,const auto&j){return pair.matches(db,b,r,o,j,machine);},&pair,machine);
}
} // namespace NormalDraftRoleAuthority
