// Native private Store transition contract only. Synthetic metadata and
// controlled Session response; no source reading, Qt UI, real recognition,
// provider request or native timeline write. NOT an actual user journey.
#define main normal_intent_existing_unit_main
#include "normal_draft_intent_proposal_unit.cpp"
#undef main
#include "normaldraftrolehandoff.h"
#include "normaldraftrolepaired.h"
#include <QTemporaryDir>
#include "core/connectionkeys.h"
namespace H=NormalDraftRoleHandoff;
namespace C=SourceUnderstandingCatalog;
namespace {
struct Fixture {
    QTemporaryDir tmp;
    Store db{tmp.filePath("library")};
    const QString pid=newId(),mid=newId(),jid=newId(),cid=newId();
    const QString text="Please make a coherent editable sequence.";
    const quint64 epoch=11,credentialGeneration=7;
    quint64 liveEpoch=epoch,liveCredentialGeneration=credentialGeneration;
    QJsonObject doc,config,snapshot,owner,job,claim,attempt,basis,policy;
    bool current=true;
    H::LiveState liveState()const{
        return {current&&ConnectionKeys::read(tmp.filePath("library"),cid).isEmpty(),liveEpoch,liveCredentialGeneration};
    }
    Fixture(bool musicOnly=false,bool voiceEnd=false){
        require(tmp.isValid(),"isolated synthetic Store");
        const auto item=[&](const QString&kind,int duration){
            auto row=QJsonObject{{"id",newId()},{"kind",kind},{"name","synthetic metadata"},
                {"path",tmp.filePath(newId())},{"imported",true},{"durationMs",duration}};
            // Structural fixture marker, never claimed to be actual source SHA.
            row["contentId"]=C::hash(row);return row;
        };
        QJsonArray assets{item("video",6000),item("video",6000)};
        if(!musicOnly)assets.append(item("audio",5000));
        assets.append(item("audio",3000));
        if(!musicOnly)assets.append(item("subtitle",0));
        doc={{"id",pid},{"name","Synthetic native private fixture"},{"revision",1},{"clips",QJsonArray{}},
             {"assets",assets},{"width",160},{"height",90},{"fps",25}};
        db.saveDocument(doc);
        config={{"id",cid},{"kind","api"},{"endpoint","http://127.0.0.1:18000/v1"},{"model","intent-model"},
            {"vision",true},{"visionModel","intent-model"}};
        db.put("connections",cid,config);
        QStringList selected;for(auto v:assets)selected.append(v.toObject().value("id").toString());
        NormalDraftIntentProposal::Session session;const auto alive=[&]{return current;};
        require(session.prepare(text,doc,pid,mid,jid,"whole_imported",selected,config,alive),"synthetic real session preparation");
        const auto wire=session.takeWire(doc,config,alive);auto candidate=sample(wire);
        if(musicOnly){
            const QJsonValue null(QJsonValue::Null);
            auto role=candidate.value("voice").toObject();role["gainBp"]=2500;
            candidate["music"]=role;candidate["voice"]=QJsonObject{{"state","none"},{"source",null},{"placement",null},{"gainBp",null}};
            candidate["captions"]=QJsonObject{{"state","none"},{"source",null},{"placement",null}};
        }
        if(voiceEnd)candidate["duration"]=QJsonObject{{"mode","voice_end"},{"minMs",QJsonValue(QJsonValue::Null)},{"maxMs",QJsonValue(QJsonValue::Null)}};
        require(session.consume(raw(candidate),doc,config,alive),"synthetic bounded candidate accepted");
        const auto review=session.localReview(doc,config,alive);
        basis=session.confirm(review.value("confirmation").toString(),review.value("candidateHash").toString(),true,doc,config,alive);
        require(!basis.isEmpty(),"synthetic one-shot native consent fixture");
        policy={{"candidateHash",basis.value("candidateHash")},
            {"total",voiceEnd?QJsonObject{{"mode","voice_end"}}:QJsonObject{{"mode","fixed"},{"ms",6000}}},
            {"minSlots",1},{"maxSlots",3},{"goal","prefer coherent visual sequence"},{"taste","neutral"}};
        const auto route=ProjectRoute::resolve(text,pid,db.list("projects"));
        const auto certificate=ProjectRoute::certificate(route,pid,mid,text,doc);
        require(route.state==ProjectRoute::State::Active&&!certificate.isEmpty(),"exact synthetic project route");
        claim={{"version",2},{"mode","normal_draft_intent"},{"writeAuthority",false},{"project",pid},{"owner",mid},{"job",jid},
            {"revision",1},{"snapshotHash",basis.value("beforeHash")},{"ownerHash",basis.value("ownerHash")},
            {"scopeHash",basis.value("scopeHash")},{"projectRouteHash",ScopeEvidence::snapshotHash(certificate)},
            {"epoch",QString::number(epoch)},{"projectedTextHash",basis.value("ownerHash")}};
        attempt={{"version",2},{"claim",claim},{"state","dispatched"},{"payloadHash",C::hash(wire)}};
        owner={{"id",mid},{"role","user"},{"status","done"},{"text",text},{"connectionId",cid},
            {"requestedModel","intent-model"},{"ownerProjectRoute",certificate},{SelectionIntentProposal::claimKey,claim}};
        job={{"id",jid},{"scope",pid},{"projectId",pid},{"messageId",mid},{"prompt",text},
            {"status","awaiting_input"},{"stage","readonly_intent_review"},{"authorityMode",SelectionIntentProposal::mode},
            {"requiresTimelineEdit",false},{"adviceOnly",true},{"analysisOnly",false},{"wantsExport",false},
            {"readonlyIntentNoWrite",true},{"outcomeNotVerified",true},{"commands",QJsonArray{}},{"connectionId",cid},
            {"requestedModel","intent-model"},{"ownerProjectRoute",certificate},{SelectionIntentProposal::claimKey,claim}};
        db.put("jobs",jid,job);db.put("jobHeads",jid,jobSummary(job));db.put("chat/"+pid,mid,owner);
        db.put(SelectionIntentProposal::space,"job/"+jid,claim);db.put(SelectionIntentProposal::space,"owner/"+mid,claim);
        db.put(SelectionIntentProposal::space,"attempt/"+jid,attempt);
        const auto recognition=SourceUnderstandingPlanProof::recognitionRoute(config,"intent-model");
        const QJsonObject consent{{"version",2},{"mode","all_imported"},{"remoteVisual",true},{"localSpeech",true},{"refresh",false},
            {"samplingPolicyFingerprint",C::hash(QJsonObject{{"fixture",1}})},{"configurationFingerprint",C::hash(recognition)},
            {"chunkMs",600000},{"budget",QJsonObject{{"assets",8},{"chunks",8},{"frames",24},{"remotePosts",16},{"sourceMs",100000},{"sourceBytes",1048576}}},
            {"localKinds",QJsonArray{"audio_wav","subtitle_srt"}}};
        snapshot={{"project",pid},{"revision",1},{"basis",C::ownerBasisFor(doc)},{"route",recognition},{"consent",consent},{"queue",""}};
    }
    std::unique_ptr<H::Prepared> prepare(quint64 claimedEpoch=11){return H::Prepared::freeze(db,basis,policy,doc,job,owner,claim,attempt,config,snapshot,claimedEpoch,credentialGeneration,[&]{return liveState();});}
    // Keep intentionally altered rows consistent with their private claim
    // mirrors, so a rejection cannot accidentally be from a row mismatch.
    void persistOwnerJob(){
        db.put("jobs",jid,job);db.put("jobHeads",jid,jobSummary(job));db.put("chat/"+pid,mid,owner);
    }
    void replaceCertificate(QJsonObject proof){
        claim["projectRouteHash"]=ScopeEvidence::snapshotHash(proof);attempt["claim"]=claim;
        owner["ownerProjectRoute"]=proof;job["ownerProjectRoute"]=proof;
        owner[SelectionIntentProposal::claimKey]=claim;job[SelectionIntentProposal::claimKey]=claim;
        persistOwnerJob();
        db.put(SelectionIntentProposal::space,"job/"+jid,claim);db.put(SelectionIntentProposal::space,"owner/"+mid,claim);
        db.put(SelectionIntentProposal::space,"attempt/"+jid,attempt);
    }
    void unchanged(){require(db.get("documents",pid)==doc&&db.get("jobs",jid)==job&&db.get("chat/"+pid,mid)==owner&&
        db.get(H::space,jid).isEmpty()&&!db.hasRoundEdits(pid,jid)&&db.get(SelectionIntentProposal::space,"terminal/"+jid).isEmpty(),
        "no mutation on rejected native contract");}
};
}
int main(int argc,char**argv){
    QCoreApplication app(argc,argv);
    qputenv("ANTCUT_SOURCE_UNDERSTANDING_LOCAL_KINDS_ENABLE","1");
    try{
        for(auto mode:QStringList{"mixed","music","voice-end"}){
            Fixture f(mode=="music",mode=="voice-end");
            auto prepared=f.prepare();require(bool(prepared),"private handoff shape");
            const auto lease=prepared->commit(f.db,[&]{return f.liveState();});
            require(!lease.isEmpty()&&lease.value("normalBasis")==f.basis&&lease.value("normalPolicy")==f.policy&&
                lease.value("normalHandoff").toObject().value("epoch")==QString::number(f.epoch+1),"one-way native RAM lease");
            const auto job=f.db.get("jobs",f.jid),owner=f.db.get("chat/"+f.pid,f.mid),head=f.db.get("jobHeads",f.jid);
            require(job.value(H::lineageKey)==lease.value("normalHandoff")&&owner.value(H::lineageKey)==job.value(H::lineageKey)&&
                f.db.get(H::space,f.jid)==job.value(H::lineageKey)&&job.value(NormalDraftIntentProposal::marker)==f.basis&&
                owner.value(NormalDraftIntentProposal::marker)==f.basis&&
                job.value(SelectionIntentProposal::claimKey)==f.claim&&owner.value(SelectionIntentProposal::claimKey)==f.claim&&
                f.db.get(SelectionIntentProposal::space,"attempt/"+f.jid)==f.attempt&&
                f.db.get(SelectionIntentProposal::space,"job/"+f.jid)==f.claim&&f.db.get(SelectionIntentProposal::space,"owner/"+f.mid)==f.claim&&
                job.value("status")=="awaiting_input"&&job.value("stage")==H::stage&&job.value("authorityMode")==H::mode&&
                job.value("sourceComposeContinuationVersion")==1&&job.value("requiresTimelineEdit")==true&&job.value("wantsExport")==false&&
                !head.contains(NormalDraftIntentProposal::marker)&&!head.contains(H::lineageKey)&&
                f.db.get("documents",f.pid)==f.doc&&!f.db.hasRoundEdits(f.pid,f.jid)&&
                f.db.get(SelectionIntentProposal::space,"terminal/"+f.jid).isEmpty()&&
                !f.db.applied("dialogue-terminal/"+f.jid),"atomic paired transition preserves old deny latch; no edit/recognition receipt");
            require(prepared->commit(f.db,[&]{return f.liveState();}).isEmpty()&&!f.prepare(),"consume once; persisted state cannot reconstruct");
        }
        // A real Store transition supplies a move-only native lease. These
        // controls exercise paired identity/epoch guards, not actual recognition.
        for(auto mode:QStringList{"baseline","owner_epoch","credential_epoch","registry","claim","attempt","stopped"}){
            Fixture f;auto prepared=f.prepare();require(bool(prepared),"paired native preparation");
            const auto live=[&]{return f.liveState();};
            auto token=prepared->commitForContinuation(f.db,live);
            require(bool(token)&&!prepared->commitForContinuation(f.db,live),"one-use non-reconstructable lease");
            ++f.liveEpoch;
            auto run=NormalDraftRolePaired::Run::adopt(f.db,std::move(token),live);
            require(bool(run)&&run->current(f.db,live),"native paired owner current");
            if(mode=="owner_epoch")++f.liveEpoch;
            if(mode=="credential_epoch")++f.liveCredentialGeneration;
            if(mode=="registry"){auto changed=f.config;changed["visionModel"]="other";f.db.put("connections",f.cid,changed);}
            if(mode=="claim"){auto changed=f.claim;changed["epoch"]="other";f.db.put(SelectionIntentProposal::space,"owner/"+f.mid,changed);}
            if(mode=="attempt"){auto changed=f.attempt;changed["state"]="cancelled";f.db.put(SelectionIntentProposal::space,"attempt/"+f.jid,changed);}
            if(mode=="stopped")run->revoke();
            require(run->current(f.db,live)==(mode=="baseline"),"actual native paired current control");
            require(!run->bind(f.db,newId(),C::hash(QJsonObject{{"fixture",1}}),live)&&
                run->resolution(f.db,QJsonObject{{"status","completed"}},live).isEmpty()&&
                f.db.get(NormalDraftRolePaired::childSpace,f.jid).isEmpty()&&f.db.get("documents",f.pid)==f.doc&&
                !f.db.hasRoundEdits(f.pid,f.jid),"no actual child means no resolution, edit or receipt");
        }
        // Native Store/catalogue contract with generated metadata-only
        // source files. Controlled terminal state is a test seam, not a
        // recognition receipt or worker execution. RoleUniverse still must
        // independently qualify actual receipts/fresh held bytes.
        for(auto mode:QStringList{"bind-resolve","adopt-drift","wrong-stamps","wrong-route","wrong-mint-generation",
                                   "wrong-child","wrong-epoch","wrong-generation","wrong-mirror","source-drift","wrong-terminal-summary"}){
            Fixture f;auto prepared=f.prepare();require(bool(prepared),"exact paired source preparation");
            const auto live=[&]{return f.liveState();};
            auto token=prepared->commitForContinuation(f.db,live);require(bool(token),"live token");
            ++f.liveEpoch;
            if(mode=="adopt-drift"){auto parent=f.db.get("jobs",f.jid);parent["manualTechnical"]=true;f.db.put("jobs",f.jid,parent);
                require(!NormalDraftRolePaired::Run::adopt(f.db,std::move(token),live),"exact committed job drift denied");continue;}
            auto paired=NormalDraftRolePaired::Run::adopt(f.db,std::move(token),live);require(bool(paired),"exact committed adoption");
            const auto desc=SourceRecognitionView::descriptors(f.doc);
            for(auto v:desc){QFile file(v.toString());require(file.open(QIODevice::WriteOnly|QIODevice::NewOnly)&&file.write("synthetic local metadata fixture")>0&&file.flush(),"isolated generated source bytes");}
            auto stamps=SourceRecognitionView::physicalStamps(desc);require(!stamps.isEmpty()&&SourceRecognitionView::stampsValid(f.doc,stamps),"actual generated paths stat stamps");
            if(mode=="wrong-stamps"){auto x=stamps.value(stamps.keys().first()).toObject();x["stamp"]="wrong";stamps[stamps.keys().first()]=x;}
            const auto mid=newId(),jid=newId();
            const auto consent=f.snapshot.value("consent").toObject();
            QJsonObject owner{{"id",mid},{"role","user"},{"status","pending"},{"text","synthetic recognition fixture"},
                {"analysisOnly",true},{"sourceUnderstandingQueue","not_committed"},{"analysisRequest",QJsonObject{{"allImported",true}}},
                {"connectionId",f.cid},{"requestedModel","intent-model"},{"sourceUnderstandingConsent",consent},
                {"sourceUnderstandingBasis",C::ownerBasisFor(f.doc)},{"sourceRecognitionUiVersion",1}};
            if(mode=="wrong-route")owner["requestedModel"]="other-model";
            f.db.put("chat/"+f.pid,mid,owner);
            SourceRecognitionView::freezeSources(f.db,f.pid,mid,stamps);
            const C::OwnerPermit permit{f.pid,mid,1,consent,[&]{return f.liveState().current;}};
            const auto key=C::createAllImported(f.db,permit);require(!key.isEmpty(),"actual native catalogue generation0");
            owner["sourceUnderstandingQueue"]=key;f.db.put("chat/"+f.pid,mid,owner);SourceRecognitionView::remember(f.db,f.pid,key);
            if(mode=="wrong-mint-generation"){auto state=C::state(f.db,key);C::bump(f.db,key,state);}
            const bool bound=paired->bind(f.db,mid,key,live);
            const bool badBind=QStringList{"wrong-stamps","wrong-route","wrong-mint-generation"}.contains(mode);
            require(bound==!badBind,"native exact owner/manifest/stamps/gen0 bind");
            if(badBind){require(f.db.get(NormalDraftRolePaired::childSpace,f.jid).isEmpty(),"bad child leaves private binding absent");continue;}
            QJsonObject child{{"id",jid},{"scope",f.pid},{"projectId",f.pid},{"messageId",mid},{"status","queued"},{"stage","analyze"},
                {"sourceUnderstandingQueue",key},{"analysisOnly",true},{"requiresTimelineEdit",false},{"adviceOnly",true},{"wantsExport",false},
                {"connectionId",f.cid},{"requestedModel","intent-model"}};
            f.db.put("jobs",jid,child);f.db.put("jobHeads",jid,jobSummary(child));
            if(mode=="wrong-child"){auto wrong=child;wrong["id"]=newId();require(!paired->bindDispatched(f.db,wrong,live),"foreign child not dispatched");continue;}
            require(paired->bindDispatched(f.db,child,live)&&!paired->bindDispatched(f.db,child,live),"exact one-shot native child dispatch gen0");
            child["status"]="running";owner["status"]="running";f.db.put("jobs",jid,child);f.db.put("jobHeads",jid,jobSummary(child));f.db.put("chat/"+f.pid,mid,owner);
            auto state=C::state(f.db,key),items=state.value("items").toObject();
            for(auto it=items.begin();it!=items.end();++it){auto item=it.value().toObject();item["state"]="complete";it.value()=item;}
            state["items"]=items;C::bump(f.db,key,state); // controlled terminal-state seam, never a worker/receipt
            const QJsonObject summary{{"complete",int(items.size())},{"partial",0},{"unknown",0},{"unsupported",0},{"remaining",0},{"budgetStopped",false}};
            if(mode=="wrong-epoch")++f.liveEpoch;
            if(mode=="wrong-mirror"){auto mirror=f.db.get(NormalDraftRolePaired::childSpace,f.jid);mirror["mintGeneration"]=9;f.db.put(NormalDraftRolePaired::childSpace,f.jid,mirror);}
            if(mode=="source-drift"){QFile file(desc.value(desc.keys().first()).toString());require(file.open(QIODevice::Append)&&file.write("changed")>0&&file.flush(),"actual source stat drift");}
            auto observed=summary;if(mode=="wrong-terminal-summary")observed["complete"]=0;
            const bool sealed=paired->sealCompletion(f.db,child,state,observed,live);
            const bool badSeal=QStringList{"wrong-epoch","wrong-mirror","source-drift","wrong-terminal-summary"}.contains(mode);
            require(sealed==!badSeal,"exact native completion snapshot");
            if(badSeal)continue;
            child["status"]="completed";child["sourceRecognitionSummary"]=summary;owner["status"]="done";
            f.db.put("jobs",jid,child);f.db.put("jobHeads",jid,jobSummary(child));f.db.put("chat/"+f.pid,mid,owner);
            if(mode=="wrong-generation"){auto later=C::state(f.db,key);C::bump(f.db,key,later);}
            const auto result=paired->resolution(f.db,child,live);
            require(result.isEmpty()==(mode=="wrong-generation"),"only sealed exact completed child");
            if(!result.isEmpty())require(result.value("recognition").toObject().value("job")==jid&&
                result.value("recognition").toObject().value("generation")==state.value("generation"),"exact native resolution identity");
            require(paired->resolution(f.db,child,live).isEmpty()&&f.db.get("documents",f.pid)==f.doc&&
                !f.db.hasRoundEdits(f.pid,f.jid)&&f.db.get(SelectionIntentProposal::space,"terminal/"+f.jid).isEmpty(),"no edit/terminal/receipt and one-use resolution");
        }
        for(auto mode:QStringList{"wrong_policy","wrong_epoch","wrong_alias","wrong_scope","wrong_route","foreign_child","revoke","attempt_changed"}){
            Fixture f;
            if(mode=="wrong_policy"){auto total=f.policy.value("total").toObject();total["ms"]=5000;f.policy["total"]=total;}
            if(mode=="wrong_epoch")f.claim["epoch"]="99";
            if(mode=="wrong_alias"){auto aliases=f.basis.value("aliases").toObject();aliases[aliases.keys().first()]=newId();f.basis["aliases"]=aliases;}
            if(mode=="wrong_scope")f.basis["scopePolicy"]="selected_only";
            if(mode=="wrong_route"){auto route=f.snapshot.value("route").toObject();route["endpoint"]="http://127.0.0.1:18001/v1";f.snapshot["route"]=route;}
            if(mode=="foreign_child")f.snapshot["queue"]="foreign";
            if(mode=="revoke"||mode=="attempt_changed"){
                auto prepared=f.prepare();require(bool(prepared),"pre-revoke shape");
                if(mode=="revoke")f.current=false;
                else{auto bad=f.attempt;bad["state"]="cancelled";f.db.put(SelectionIntentProposal::space,"attempt/"+f.jid,bad);}
                require(prepared->commit(f.db,[&]{return f.liveState();}).isEmpty(),"revoked or changed durable attempt cannot transition");
                require(prepared->commit(f.db,[&]{return f.liveState();}).isEmpty(),"failed transition is consumed");
            }else require(!f.prepare(),"invalid private handoff rejected");
            f.unchanged();
        }
        for(auto mode:QStringList{"manager","export_only","manual_technical","verified_editing","guide","switch","origin","target_revision","turn","prior_epoch"}){
            Fixture f;
            if(mode=="manager"){f.job["manager"]=true;f.persistOwnerJob();}
            else if(mode=="export_only"){f.job["exportOnly"]=true;f.persistOwnerJob();}
            else if(mode=="manual_technical"){f.owner["manualTechnical"]=true;f.persistOwnerJob();}
            else if(mode=="verified_editing"){f.job["verifiedEditing"]=true;f.persistOwnerJob();}
            else if(mode=="guide"){f.owner["guides"]=QJsonArray{QJsonObject{{"fixture",1}}};f.persistOwnerJob();}
            else if(mode!="prior_epoch"){
                auto proof=f.job.value("ownerProjectRoute").toObject();
                if(mode=="switch")proof["switched"]=true;
                if(mode=="origin")proof["origin"]=newId();
                if(mode=="target_revision")proof["targetRevision"]=2;
                if(mode=="turn")proof["turnId"]=newId();
                f.replaceCertificate(proof);
            }
            if(mode=="prior_epoch"){f.liveEpoch=f.epoch+1;require(!f.prepare(),"native live epoch differs from claimed prior epoch");}
            else require(!f.prepare(),"foreign or competing exact native owner rejected");
            f.unchanged();
        }
        for(auto mode:QStringList{"endpoint","vision","model","credential","credential_key_only","aba","epoch_after_freeze"}){
            Fixture f;auto p=f.prepare();require(bool(p),"prior native preparation");
            auto saved=f.config;const auto before=f.db.get("connections",f.cid);
            if(mode=="endpoint")saved["endpoint"]="http://127.0.0.1:18007/v1";
            else if(mode=="vision")saved["visionModel"]="changed-vision-model";
            else if(mode=="model")saved["model"]="changed-model";
            else if(mode=="credential")saved["hasKey"]=true;
            else if(mode=="credential_key_only")
                ConnectionKeys::write(f.tmp.filePath("library"),f.cid,QStringLiteral("SYNTHETIC-NATIVE-FIXTURE-ONLY"));
            else if(mode=="aba")saved["visionModel"]="temporary-vision-model";
            else f.liveEpoch++;
            if(QStringList{"endpoint","vision","model","credential","aba"}.contains(mode)){
                // Truly mutate the persisted isolated SQLite registry.
                f.db.put("connections",f.cid,saved);
                require(f.db.get("connections",f.cid)!=before,"actual changed persisted registry");
            }
            if(mode=="credential"){
                ConnectionKeys::write(f.tmp.filePath("library"),f.cid,QStringLiteral("SYNTHETIC-NATIVE-FIXTURE-ONLY"));
            }
            if(mode=="aba"){
                f.db.put("connections",f.cid,before);f.liveCredentialGeneration++;
                require(f.db.get("connections",f.cid)==before,"actual registry restored but native generation retired");
            }
            require(p->commit(f.db,[&]{return f.liveState();}).isEmpty(),"actual persisted config or native generation mutation denies commit");
            require(p->commit(f.db,[&]{return f.liveState();}).isEmpty(),"one-way attempt retired");
            if(mode=="credential"||mode=="credential_key_only")
                ConnectionKeys::remove(f.tmp.filePath("library"),f.cid);
            f.unchanged();
        }
        std::cout<<"NORMAL_DRAFT_ROLE_HANDOFF_UNIT_ONLY synthetic metadata, atomic Store transition; no actual source or provider\n";
        return 0;
    }catch(const std::exception&e){std::cerr<<e.what()<<"\n";return 1;}
}
