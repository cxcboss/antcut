#include "currenttimelineevidence.h"
#include "typedproposalproof.h"
#include "studio.h"
#include "common.h"
#include "core/managercontext.h"
#include "editplan.h"
#include "scopeevidence.h"
#include "turnexecutioncontract.h"
#include "standardconsultation.h"
#include "providergenericaliaspilot.h"
#include "projectroute.h"
#include "core/diagnostics.h"
#include "guidancelifecycle.h"
#include <QTimer>
namespace Read=RecognizedMaterialReadHost;

// A response may finish the conversational turn without finishing an edit.
// Persist its terminal job, owner message and one stable assistant response
// together, so cold recovery cannot replay an edit or duplicate the question.
void Studio::completeDialogue(QJsonObject job,const QString&text,bool needsInput,const QJsonArray &requeueGuidance,bool detachGuidanceLifecycle){
    const auto id=job["id"].toString(),scope=job["scope"].toString(),turn=job["messageId"].toString();
    const auto terminalKey="dialogue-terminal/"+id;
    if(db.applied(terminalKey))return;
    if(sourceComposeContinuation.value("job")==id&&sourceComposeContinuation.value("entered")==true)sourceComposeContinuation={};
    const auto actual=db.get("jobs",id);
    require(!id.isEmpty()&&!scope.isEmpty()&&!turn.isEmpty()&&actual["status"]=="running"&&
        actual["messageId"]==turn&&actual["scope"]==scope,"对话任务已变化");
    // Only a host-verified, bounded observation selection owns this
    // evidence body. Generic model questions keep the old 200-char limit.
    auto reply=job["readEvidenceHostAnswer"].toBool()?text.trimmed().left(600):
        needsInput?ManagerContext::safeText(text,200):text.trimmed().left(2200);
    require(!reply.isEmpty(),"对话回复为空");
    const auto localOwner=db.get("chat/"+scope,turn);
    const bool ordinaryLocal=Read::ordinaryMarked(db,actual,localOwner);
    const auto monitor=ordinaryLocal?currentTimelineEvidenceMonitors.value(id):nullptr;
    const bool ordinaryVerified=monitor&&!monitor->cancelled.load()&&monitor->ownerProject==scope&&
        Read::ordinaryBound(db,actual,localOwner,monitor->ownerAdmissionHash)&&
        job.value(Read::ordinaryKey)==actual.value(Read::ordinaryKey)&&
        job["readEvidenceHostAnswer"]==true&&actual["currentTimelineEvidenceAttempted"]==true&&
        actual["turnExecutionContract"]==job["turnExecutionContract"]&&this->scope()==scope&&current["id"]==scope&&
        !db.get("paused",scope)["value"].toBool()&&activeJobs.contains(id);
    if(ordinaryLocal){
        require(needsInput||(ordinaryVerified&&!job.contains("typedIntentKey")&&!job.contains("creativeIntentKey")&&
            !StandardConsultation::marked(actual,localOwner)),"本批证据待核对");
        job["localEvidenceOnly"]=true;
    }
    bool partial=false;
    if(!needsInput&&!job.contains("typedIntentKey")&&!job.contains("creativeIntentKey")){
        const auto cert=job.value("turnExecutionContract").toObject();
        const auto pid=job.value("projectId").toString();
        const auto&owner=localOwner;
        // Only the dedicated native-read stage may complete the finite
        // source observation query; the ordinary model dialogue is unchanged.
        const auto localRead=job.value("currentTimelineEvidenceAtSend").toObject();
        const bool recognizedEvidence=(ordinaryLocal?ordinaryVerified:Read::enabled())&&
            actual.contains("recognizedMaterialReadAtSend")&&actual.value("recognizedMaterialReadAtSend")==localRead&&
            owner.value("recognizedMaterialReadAtSend")==localRead&&RecognizedMaterialReadHost::parse(job.value("prompt").toString()).matched;
        const bool currentEvidence=(recognizedEvidence||(!actual.contains("recognizedMaterialReadAtSend")&&CurrentTimelineEvidence::enabled()))&&!localRead.isEmpty()&&
            actual.value("stage")=="current_timeline_evidence"&&
            actual.value("currentTimelineEvidenceAtSend")==localRead&&owner.value("currentTimelineEvidenceAtSend")==localRead&&
            (recognizedEvidence||CurrentTimelineEvidence::parse(job.value("prompt").toString()).matched)&&
            QStringList{"read","source_read"}.contains(cert.value("kind").toString());
        const bool consultationMarked=StandardConsultation::marked(actual,owner);
        bool consultation=false;
        if(consultationMarked){
            auto config=db.get("connections",job.value("connectionId").toString());
            config["model"]=chatModel(job.value("connectionId").toString(),false,pid);
            consultation=job.value(StandardConsultation::claimKey)==actual.value(StandardConsultation::claimKey)&&
                scope==this->scope()&&activeConnectionId()==job.value("connectionId").toString()&&
                StandardConsultation::current(actual,owner,db.get("documents",pid),config);
        }
        const bool ordinary=(TurnExecutionContract::dialogue(cert)||currentEvidence)&&
            TurnExecutionContract::identity(cert,job,owner)&&TurnExecutionContract::documentCurrent(cert,db.get("documents",pid));
        require(job.value("dialogueVerified").toBool()&&(consultationMarked?consultation:ordinary)&&
            !db.hasRoundEdits(pid,id)&&actual.value("commands").toArray().isEmpty(),"只读答复范围待核对");
    }
    if(job.contains("typedIntentKey")){
        // Typed query/clarification is a proposal-stage contract. A job
        // that already has a typed receipt or any legacy ACK must use its
        // separate verified partial/recovery path, never this dialogue.
        const auto journal=typedJournal(job);
        require(!actual["typedIntentAccepted"].toBool()&&journal["verified"].toArray().isEmpty()&&
            journal["legacy_applied"].toArray().isEmpty()&&actual["commands"].toArray().isEmpty(),
            "已有写入待核对，需重新发起");
    }else if(needsInput&&!job.contains("creativeIntentKey")){
        const auto pid=job["projectId"].toString();
        const auto operations=job["commands"].toArray(),steps=job["verifiedSteps"].toArray();
        bool unverified=false;
        for(qsizetype i=0;i<operations.size();++i){
            const auto c=operations.at(i).toObject();const auto sid=c["stepId"].toString();
            if(sid.isEmpty()||!EditPlan::timelineCommand(c["type"].toString())||!db.applied("delta/"+pid+"/"+id+"/"+sid))continue;
            bool proven=false;
            for(auto v:steps){const auto step=v.toObject();if(step["index"].toInteger(-1)==i&&step["result"]=="saved"&&step["revision"].toInteger(-1)>0)proven=true;}
            const auto receipt=db.get("scopedWriteReceipts",id+"/"+sid);
            const auto document=db.get("documents",pid);
            proven|=!receipt.isEmpty()&&receipt["projectId"]==pid&&receipt["stepId"]==sid&&
                receipt["afterRevision"]==document["revision"]&&receipt["afterHash"]==ScopeEvidence::snapshotHash(document);
            partial|=proven;unverified|=!proven;
        }
        require(!unverified,"此前写入记录待核对");
    }
    // A scratch project's operations are not publicly saved edits.
    if(needsInput&&job["timelineRebuildPublished"].toBool()){
        const auto receipt=db.get("creativePublicationReceipts",id);
        const auto doc=db.get("documents",job["projectId"].toString());
        require(!receipt.isEmpty()&&receipt["afterHash"]==ScopeEvidence::snapshotHash(doc)&&
            receipt["afterRevision"]==doc["revision"]&&db.applied("creative/publish/"+id),"已保存草稿待核对");
        partial=true;
    }
    if(partial)reply=QStringLiteral("已有修改已保存。")+reply;
    job["status"]=needsInput?"awaiting_input":"completed";
    job["phase"]=needsInput?"待补充":"已答复";
    job["stage"]=needsInput?"awaiting_input":"dialogue_answer";
    job["progress"]=1.;
    job["reply"]=reply;
    job["typedReadOnlyAnswer"]=!needsInput;
    if(needsInput)job["needsInputQuestion"]=reply;else job.remove("needsInputQuestion");
    job["outcomeNotVerified"]=needsInput;job["outcomePartial"]=partial;
    job["wantsExport"]=false;job.remove("error");job.remove("activityStepId");
    if(!partial){
        job["commands"]=QJsonArray{};job["index"]=0;job.remove("savedTimelineEdit");
        job.remove("verifiedRevision");job.remove("verifiedSteps");job.remove("editReview");job.remove("planSummary");
    }
    job["updatedAt"]=nowISO();
    db.transaction([&]{
        require(!db.applied(terminalKey)&&db.get("jobs",id)["status"]=="running","对话结果已变化");
        const auto owner=db.get("chat/"+scope,turn);
        require(owner["role"]=="user","找不到当前用户请求");
        if(job.contains("typedIntentKey")){
            auto basis=db.get("typedIntentBases",job["typedIntentKey"].toString());
            for(auto field:{"document","selected","priorTarget","guard","acceptedIntent","nativeCommands","unverifiedCandidate"})basis.remove(field);
            basis["state"]=needsInput?"clarified":"answered";
            basis["reason"]=reply;
            db.put("typedIntentBases",job["typedIntentKey"].toString(),basis);
        }
        if(job.contains("creativeIntentKey")&&!job["timelineRebuildPublished"].toBool()){
            const auto pid=job["projectId"].toString();
            if(pid==id)db.discardTimelineDraft(pid);
            if(job["timelineRebuildTarget"].isString())job["projectId"]=job["timelineRebuildTarget"];
            job.remove("timelineRebuildTarget");
            auto basis=db.get("creativeIntentBases",job["creativeIntentKey"].toString());
            basis.remove("sourceDescriptors");basis.remove("sourceProof");basis["state"]=needsInput?"clarified":"answered";
            db.put("creativeIntentBases",job["creativeIntentKey"].toString(),basis);
            db.erase("creativePublicationProofs",id);
        }
        if(detachGuidanceLifecycle){
            const auto durable=db.get("jobs",id);
            require(needsInput&&activeJobs.contains(id)&&GuidanceLifecycle::plainUnwritten(db,durable)&&
                job.value("guides")==durable.value("guides"),"引导期间原任务已有变化");
        }
        if(!requeueGuidance.isEmpty()){
            // The trusted host computed independent guide routes in this
            // same main-thread turn. Recheck the original no-write owner
            // and every guide's frozen message before changing any status.
            const auto current=db.get("jobs",id),doc=db.get("documents",scope);
            require(needsInput&&activeJobs.contains(id)&&GuidanceLifecycle::plainUnwritten(db,current)&&
                GuidanceLifecycle::originalCurrent(db,current,doc)&&job.value("guides")==current.value("guides"),
                "引导期间原草稿或任务已变化");
            QSet<QString> seen;QJsonArray stamps;
            for(auto value:requeueGuidance){
                const auto route=value.toObject(),before=route.value("before").toObject(),after=route.value("after").toObject();
                const auto gid=before.value("id").toString();
                QJsonObject originalGuide;
                for(auto v:current.value("guides").toArray())if(v.toObject().value("id")==gid)originalGuide=v.toObject();
                require(!seen.contains(gid)&&before==db.get("chat/"+scope,gid)&&
                    GuidanceLifecycle::independentGuide(db,originalGuide,before,doc,scope),
                    "引导消息待重新核对");
                auto expected=before;expected["status"]="queued";
                expected["connectionId"]=after.value("connectionId");expected["requestedModel"]=after.value("requestedModel");
                expected["detachedGuidance"]=after.value("detachedGuidance");
                const auto stamp=after.value("detachedGuidance").toObject();
                require(after==expected&&stamp.value("originJob")==id&&stamp.value("projectId")==scope&&
                    stamp.value("guideId")==gid&&stamp.value("connectionId")==after.value("connectionId")&&
                    stamp.value("snapshotHash")==ScopeEvidence::snapshotHash(doc)&&stamp.value("revision")==doc.value("revision"),
                    "引导目标或连接待重新核对");
                seen.insert(gid);stamps.append(stamp);
            }
            job["detachedGuidanceReceipts"]=stamps;
        }
        if(needsInput){
            if(detachGuidanceLifecycle){
                // A stale/corrupt guide.scope cannot stop another project's
                // message or leave the real local owner in steering forever.
                for(auto v:job.value("guides").toArray()){
                    const auto gid=v.toObject().value("id").toString();const auto row=db.get("chat/"+scope,gid);
                    if(gid!=turn&&row.value("role")=="user"&&row.value("status")=="steering")
                        setMessageStatus(scope,gid,"stopped");
                }
            }else setGuideStatus(job,"stopped");
            for(auto value:owner["earlyGuides"].toArray()){
                const auto guid=value.toObject()["id"].toString();
                if(guid!=turn&&db.get("chat/"+scope,guid)["status"]=="steering")setMessageStatus(scope,guid,"stopped");
            }
        }
        db.put("jobs",id,job);db.put("jobHeads",id,jobSummary(job));
        setMessageStatus(scope,turn,"done");
        // A detached guide is the actual new owner row, with its own
        // original snapshot/selection/scope. Never append old owner text
        // or a model's unaccepted response to its context.
        for(auto value:requeueGuidance)recordMessage(scope,value.toObject().value("after").toObject());
        QJsonObject message{{"id","dialogue/"+id},{"role","assistant"},{"text",reply},{"status","done"},
            {"replyTo",turn},{"jobId",id},{"terminalKind",needsInput?"question":"answer"}};
        if(job.value("localEvidenceOnly")==true)message["localEvidenceOnly"]=true;
        if(job.value("standardConsultationGeneralAdvice").toBool()){
            message["answerScope"]="general_advice_no_project_observation";
            message["factClaimsVerified"]=false;
        }
        const auto execution=assistantExecution(job);
        if(!execution.isEmpty())message["execution"]=execution;
        recordMessage(scope,message);db.markApplied(terminalKey);
    });
    typedPlanSessions.remove(id);
    cancelDirectionalFreshProof(id);
    activeJobs.remove(id);releaseSourceAnalysis(id);
    cancelPendingProposalProof("prepare/"+id);cancelPendingProposalProof("creative/prepare/"+id);cancelPendingProposalProof("creative/publish/"+id);cancelPendingProposalProof("creative/read/"+id);
    emit conversationChanged();emit jobsChanged();
    QTimer::singleShot(0,this,[this,scope]{safe([&]{pump();dispatchNext(scope);});});
}

// Dedicated read-only worker. Neither native edit preparation nor ambient
// source analysis is entered; the only external content is the owner's
// exact prompt wrapped in the versioned consultation purpose.
void Studio::beginStandardConsultation(QJsonObject job){
    const auto id=job.value("id").toString(),pid=job.value("projectId").toString(),
        cid=job.value("connectionId").toString(),mid=job.value("messageId").toString();
    const auto doc=db.get("documents",pid),owner=db.get("chat/"+pid,mid);
    auto metadata=db.get("connections",cid);metadata["model"]=chatModel(cid,false,pid);
    const auto stillCurrent=[this,id,pid,cid,mid](const QJsonObject&currentJob){
        if(shuttingDown||!activeJobs.contains(id)||scope()!=pid||current.value("id")!=pid||activeConnectionId()!=cid||db.hasRoundEdits(pid,id)||
            !ProjectRoute::jobValid(db,currentJob))return false;
        auto config=db.get("connections",cid);config["model"]=chatModel(cid,false,pid);
        return StandardConsultation::current(currentJob,db.get("chat/"+pid,mid),db.get("documents",pid),config);
    };
    const auto hold=[this](QJsonObject j,QString reason){completeDialogue(j,reason,true);};
    if(!stillCurrent(job)){hold(job,QStringLiteral("当前咨询依据待核对，请重新发起。"));return;}
    if(job.value("standardConsultationDispatched").toBool()){
        hold(job,QStringLiteral("上次答复未确认，请重新发起。"));return;
    }
    const auto claim=job.value(StandardConsultation::claimKey).toObject();
    if(claim.value("kind")!="answer"){
        hold(job,QStringLiteral("请明确是咨询还是实际修改。"));return;
    }
    const auto prompt=owner.value("text").toString();
    const auto envelope=ProviderRequest::envelope(StandardConsultation::payload(prompt));
    if(!envelope||!ProviderFinalEgressGuard::validate(envelope.envelope,doc,job).allowed()){
        hold(job,QStringLiteral("咨询含有本地资料，请精简问题。"));return;
    }
    if(metadata.value("kind")!="api"){
        const auto answer=EditOutcome::localHowTo(prompt);
        if(answer.isEmpty()){hold(job,QStringLiteral("当前模型不支持咨询，请选 API 模型。"));return;}
        job["dialogueVerified"]=true;job["standardConsultationAnsweredLocally"]=true;
        job["standardConsultationGeneralAdvice"]=true;job["standardConsultationFactClaimsVerified"]=false;
        completeDialogue(job,StandardConsultation::presentedAdvice(answer),false);return;
    }
    QJsonObject transport;
    try{
        auto config=connectionConfig(cid);config["model"]=metadata.value("model");
        transport=ProviderGenericAliasPilot::connection(config);
    }catch(const std::exception&){hold(job,QStringLiteral("模型连接不可用，请检查设置。"));return;}
    if(transport.isEmpty()){hold(job,QStringLiteral("模型连接不可用，请检查设置。"));return;}
    const auto epoch=epochs.value(id);
    const QJsonObject route{{"version",1},{"kind","api"},{"endpoint",transport.value("endpoint")},{"model",transport.value("model")}};
    const QJsonObject request{{"op","standardConsultation"},{"providerEnvelope",envelope.envelope},
        {"connection",transport},{"plannerRoute",route}};
    // Durable one-attempt marker: cold recovery cannot silently replay a
    // possibly completed external request or convert this read into an edit.
    job["standardConsultationDispatched"]=true;updateJob(job);
    Diagnostics::record("consultation.requested",{{"jobId",Diagnostics::id(id)},{"provider","api"}});
    launchWorker(id,request,[this,id,pid,cid,epoch,stillCurrent,expectedTransport=transport](QJsonObject result,QString error){
        auto currentJob=db.get("jobs",id);
        logUsage(result,currentJob,"consultation");
        if(epochs.value(id)!=epoch||!activeJobs.contains(id))return;
        if(!stillCurrent(currentJob)||!currentJob.value("standardConsultationDispatched").toBool()){
            completeDialogue(currentJob,QStringLiteral("咨询范围已变化，请重新发起。"),true);return;
        }
        // A same-id/same-endpoint credential or route configuration
        // change cannot validate a late answer. Compare the effective
        // dispatch configuration in memory only; never persist credentials.
        try{
            auto config=connectionConfig(cid);config["model"]=chatModel(cid,false,pid);
            if(ProviderGenericAliasPilot::connection(config)!=expectedTransport){
                completeDialogue(currentJob,QStringLiteral("咨询模型连接已变化，请重新发起。"),true);return;
            }
        }catch(const std::exception&){
            completeDialogue(currentJob,QStringLiteral("咨询模型连接待核对，请重新发起。"),true);return;
        }
        const auto raw=result.value("rawCandidate");
        const auto answer=error.isEmpty()&&raw.isString()?StandardConsultation::reply(raw.toString().toUtf8(),db.get("documents",pid),currentJob):QJsonObject{};
        if(answer.isEmpty()){
            Diagnostics::record("consultation.refused",{{"jobId",Diagnostics::id(id)},{"reason","answer_invalid"}});
            completeDialogue(currentJob,QStringLiteral("未取得可靠答复，请重新发起。"),true);return;
        }
        const bool needsInput=answer.value("disposition")=="clarify";
        currentJob["dialogueVerified"]=!needsInput;
        currentJob["standardConsultationFactClaimsVerified"]=false;
        if(!needsInput)currentJob["standardConsultationGeneralAdvice"]=true;
        Diagnostics::record("consultation.answered",{{"jobId",Diagnostics::id(id)},{"clarify",needsInput}});
        const auto text=needsInput?answer.value("question").toString():StandardConsultation::presentedAdvice(answer.value("advice").toString());
        completeDialogue(currentJob,text,needsInput);
    });
}
