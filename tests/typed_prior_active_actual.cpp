// Actual Qt/Rust typed authority and user-confirmed preview receipts must
// remain actively applied before a new historical locator can be trusted.
#define main old_rebuild_fixture_main
#include "provider_rebuild_actual.cpp"
#undef main
#include "typedintent.h"
#include "priorreference.h"
#include <QPointer>
#include <memory>
#include <sqlite3.h>
namespace {
QString toneVideo(const QTemporaryDir&tmp,const QString&name,const QString&color,int hz){
    const auto path=tmp.filePath(name);
#ifdef Q_OS_WIN
    constexpr auto encoder="libopenh264";
#else
    constexpr auto encoder="libx264";
#endif
    require(QProcess::execute("ffmpeg",{"-nostdin","-v","error","-y","-f","lavfi","-i",
        "color="+color+":s=160x90:r=25:d=3","-f","lavfi","-i",QStringLiteral("sine=frequency=%1:sample_rate=48000:duration=3").arg(hz),
        "-t","3","-threads","1","-c:v",encoder,"-pix_fmt","yuv420p","-c:a","aac",path})==0,"actual sound-bearing fixture");
    return path;
}
void retain(const QString&dir,const QString&name,const QJsonObject&o){
    QFile f(QDir(dir).filePath(name));const auto bytes=QJsonDocument(o).toJson(QJsonDocument::Indented);
    require(f.open(QIODevice::WriteOnly|QIODevice::NewOnly)&&f.write(bytes)==bytes.size(),"actual synthetic evidence");
}
void candidate(const Capture&c,QTcpSocket*sock,const QString&owner,const QString&target,double gain){
    const auto con=c.context.value("typedIntentContract").toObject();
    require(con.value("mode")=="propose"&&!con.contains("guard")&&!con.contains("intentSpec"),"provider receives proposal schema, not answer");
    const QJsonObject op{{"op","volume"},{"clip_id",target},{"gain",gain}};
    const QJsonObject intent{{"schema_version",1},{"binding",con.value("binding")},{"kind","edit"},{"objective",owner},
        {"target_ids",QJsonArray{target}},{"commands",QJsonArray{op}},{"postconditions",QJsonArray{QJsonObject{
        {"kind","clip_fields"},{"clip_id",target},{"fields",QJsonObject{{"volume",gain}}}}}},
        {"export_ticket_id",QJsonValue::Null},{"clarification",QJsonValue::Null}};
    Loopback::answer(sock,{{"reply","candidate only"},{"commands",QJsonArray{}},{"intentSpec",intent},
        {"intentEvidence",QJsonArray{QJsonObject{{"clip_id",target},{"op","volume"},{"user_text",owner}}}}});
}
void run(const QString&root,const QString&mode){
    QTemporaryDir tmp(QDir(root).filePath(mode+"-XXXXXX"));require(tmp.isValid(),"fixture");tmp.setAutoRemove(false);
    const auto a=toneVideo(tmp,"PRIVACY_PEER.mp4","red",440),b=toneVideo(tmp,"PRIVACY_TARGET.mp4","blue",660),dir=tmp.filePath("store");
    auto hash=[](const QString&p){QFile f(p);QCryptographicHash h(QCryptographicHash::Sha256);
        require(f.open(QIODevice::ReadOnly)&&h.addData(&f),"actual source SHA");return h.result();};
    const auto ah=hash(a),bh=hash(b);
    Store db(dir);Loopback ep;auto media=std::make_unique<MediaEngine>();auto s=std::make_unique<Studio>(dir,media.get());
    require(s->saveConnection({{"id","typed-prior"},{"name","synthetic"},{"kind","api"},{"model","mimo-fixture"},{"vision",false},
        {"visionAuto",false},{"endpoint",ep.url()}}),s->error());
    s->newProject("Synthetic typed history");const auto pid=s->projectId();s->importUrls({QUrl::fromLocalFile(a),QUrl::fromLocalFile(b)});
    waitFor([&]{return s->timelineClips().size()==2&&!s->busy();},"actual typed imports");
    const auto rows=db.get("documents",pid).value("clips").toArray();
    const auto peer=rows.at(0).toObject().value("id").toString(),target=rows.at(1).toObject().value("id").toString();
    const bool confirmed=mode.startsWith("confirmed-"),retired=mode.endsWith("-retired"),redo=mode.endsWith("-redo"),late=(mode.endsWith("-late")||mode=="typed-basis-missing");
    const bool replaced=mode=="typed-basis-replaced",retiredRow=mode=="typed-retired-inconsistent",basisLate=mode=="typed-basis-late",missing=mode=="typed-basis-missing";
    if(mode=="typed-historical-conflict"){
        qputenv("ANTCUT_STRUCTURED_INTENT_ENABLE","0");s->setActiveConnectionId("local");
        const auto seed=db.get("documents",pid);
        const QString preceding="把第1个视频音量调到50%，不是删除";
        require(s->send(preceding),s->error());
        waitFor([&]{return terminal(jobFor(db,pid,preceding))&&!s->busy();},"actual unique prior edit");
        const auto prior=jobFor(db,pid,preceding),before=db.get("documents",pid);
        const auto priorId=prior.value("id").toString(),sid=prior.value("commands").toArray().first().toObject().value("stepId").toString(),key=priorId+"/"+sid;
        require(prior.value("status")=="completed"&&db.hasSingleActiveAIRoundEdit(pid,priorId)&&
            ScopeEvidence::referenceRow(before,peer).value("volume")==.5&&ScopeEvidence::referenceRow(before,target)==ScopeEvidence::referenceRow(seed,target)&&
            db.applied(key)&&db.applied("delta/"+pid+"/"+key)&&PriorReference::bind(db,prior,before).value("targetId")==peer,
            "actual prior unique peer and atomic receipt");
        const auto receipt=db.get("typedIntentReceipts",key);
        require(!receipt.isEmpty(),"exact prior receipt");
        const QString conflict="把刚才的第2段视频静音";
        require(s->send(conflict),s->error());
        waitFor([&]{return terminal(jobFor(db,pid,conflict))&&!s->busy();},"actual inconsistent historical ordinal terminal");
        const auto refused=jobFor(db,pid,conflict),after=db.get("documents",pid);
        const auto rid=refused.value("id").toString();
        int assistantRows=0;for(auto v:db.list("chat/"+pid)){
            const auto row=v.toObject();if(row.value("role")=="assistant"&&row.value("jobId")==rid){++assistantRows;
                require(row.value("text").toString()==refused.value("reply").toString(),"actual clarification is the displayed one question");}
        }
        require(refused.value("status")=="awaiting_input"&&refused.value("stage")=="awaiting_input"&&
            refused.value("reply")==refused.value("needsInputQuestion")&&refused.value("needsInputQuestion").toString().contains("重新指定片段")&&
            refused.value("commands").toArray().isEmpty()&&!refused.value("outcomePartial").toBool()&&
            db.applied("dialogue-terminal/"+rid)&&assistantRows==1&&!db.hasRoundEdits(pid,rid)&&
            db.get("typedIntentReceipts",key)==receipt&&db.hasSingleActiveAIRoundEdit(pid,priorId)&&after==before&&ep.posts.isEmpty(),
            "conflicting historical target asks once, no actual edit or provider call");
        // Explicit current ordinal remains usable after a clarification,
        // independently of the prior locator. Exact protected peer stays.
        const QString explicitCurrent="把第2段视频静音";
        require(s->send(explicitCurrent),s->error());
        waitFor([&]{return terminal(jobFor(db,pid,explicitCurrent))&&!s->busy();},"actual explicitly named current target");
        const auto fixed=jobFor(db,pid,explicitCurrent),result=db.get("documents",pid);
        const auto fid=fixed.value("id").toString(),fsid=fixed.value("commands").toArray().first().toObject().value("stepId").toString(),fk=fid+"/"+fsid;
        auto expected=ScopeEvidence::referenceRow(before,target);expected["volume"]=0;
        // The explicit current target is allowed by the independently
        // verified finite legacy scope route, not forced to the prior typed
        // path. The exact native edit must preserve the previous audioDetached
        // representation, including absence.
        const auto scoped=db.get("scopedWriteReceipts",fk);
        require(fixed.value("status")=="completed"&&!fixed.value("typedIntentKey").isString()&&db.hasSingleActiveAIRoundEdit(pid,fid)&&
            scoped.value("version")==2&&scoped.value("projectId")==pid&&scoped.value("ownerTurn")==fixed.value("messageId")&&
            scoped.value("stepId")==fsid&&scoped.value("targetId")==target&&scoped.value("afterRevision")==result.value("revision")&&
            result.value("revision").toInteger()==before.value("revision").toInteger()+1&&
            db.applied(fk)&&db.applied("delta/"+pid+"/"+fk)&&
            ScopeEvidence::referenceRow(result,target)==expected&&ScopeEvidence::referenceRow(result,peer)==ScopeEvidence::referenceRow(before,peer)&&
            result.value("assets")==before.value("assets")&&hash(a)==ah&&hash(b)==bh&&ep.posts.isEmpty(),"current explicit target succeeds without historical guessing");
        retain(tmp.path(),"historical-conflict.json",{{"seed",seed},{"prior",prior},{"before",before},{"refused",refused},{"after",after},{"explicitCurrent",fixed},{"result",result}});
        std::cerr<<"TYPED_HISTORICAL_CONFLICT_ACTUAL PASS\n";return;
    }
    if(mode=="typed-multi-active"){
        // Actual typed multi-target execution has two native rows. It is a
        // valid active round, but never a unique historical object.
        qputenv("ANTCUT_STRUCTURED_INTENT_ENABLE","0");s->setActiveConnectionId("local");
        const QString prompt="第1段静音，第2段裁成1.2秒，其他不动";
        const auto before=db.get("documents",pid);require(s->send(prompt),s->error());
        waitFor([&]{return terminal(jobFor(db,pid,prompt))&&!s->busy();},"native multi-step prior");
        const auto j=jobFor(db,pid,prompt),after=db.get("documents",pid);const auto r=j.value("id").toString();
        require(j.value("status")=="completed"&&j.value("commands").toArray().size()==2&&
            db.hasActiveAIRoundEdits(pid,r,2)&&!db.hasSingleActiveAIRoundEdit(pid,r)&&
            ScopeEvidence::referenceRow(after,peer).value("volume")==0&&ScopeEvidence::referenceRow(after,target).value("durationMs")==1200&&
            PriorReference::bind(db,j,after).isEmpty(),"actual active two-step round with no unique locator");
        s->undoRound();require(db.get("documents",pid).value("clips")==before.value("clips")&&!db.hasActiveAIRoundEdits(pid,r,2),"actual two-step undo");
        // Public redo() is a single native edit, not redoRound(). Preserve
        // the historical final assertion below, after both real redo actions.
        // The exact intermediate row and active-state checks are additional.
        const auto firstTarget=j.value("commands").toArray().first().toObject().value("clipId").toString();
        require(firstTarget==peer||firstTarget==target,"first committed native step target");
        auto expectedInterim=before.value("clips").toArray();
        for(qsizetype i=0;i<expectedInterim.size();++i)
            if(expectedInterim.at(i).toObject().value("id")==firstTarget)
                expectedInterim[i]=ScopeEvidence::referenceRow(after,firstTarget);
        s->redo();const auto intermediate=db.get("documents",pid);
        require(intermediate.value("clips")==expectedInterim&&!db.hasActiveAIRoundEdits(pid,r,2)&&
            !db.hasSingleActiveAIRoundEdit(pid,r)&&PriorReference::bind(db,j,intermediate).isEmpty(),
            "actual partially redone single edit is not a complete active round or unique reference");
        s->redo();require(db.get("documents",pid).value("clips")==after.value("clips")&&db.hasActiveAIRoundEdits(pid,r,2),"actual two-step redo");
        require(!db.hasSingleActiveAIRoundEdit(pid,r)&&PriorReference::bind(db,j,db.get("documents",pid)).isEmpty(),
            "complete two-edit redo remains non-unique reference");
        require(hash(a)==ah&&hash(b)==bh&&ep.posts.isEmpty(),"actual multi-step preserves sources and zero remote calls");
        std::cerr<<"TYPED_PRIOR_ACTIVE typed-multi-active PASS\n";return;
    }
    const double gain=confirmed?.7:.6;QString round,key,space;
    QJsonObject prior,receipt;
    if(confirmed){
        qputenv("ANTCUT_STRUCTURED_INTENT_ENABLE","1");s->setActiveConnectionId("typed-prior");s->setSelectedClipId(peer);
        const auto prompt=QStringLiteral("请把需要调整的某个片段音量稍微调低一点");
        ep.received=[&](const Capture&c,QTcpSocket*sock){candidate(c,sock,prompt,target,gain);};
        const auto before=db.get("documents",pid);require(s->send(prompt),s->error());
        waitFor([&]{return jobFor(db,pid,prompt).value("status")=="awaiting_confirmation"||terminal(jobFor(db,pid,prompt));},"actual proposal preview");
        prior=jobFor(db,pid,prompt);round=prior.value("typedPendingProposalId").toString();
        require(prior.value("status")=="awaiting_confirmation"&&!round.isEmpty()&&db.get("documents",pid)==before,"actual isolated confirmation");
        require(s->applyPendingProposal(round),"actual apply button");
        waitFor([&]{return terminal(jobFor(db,pid,prompt));},"real applied terminal");
        prior=jobFor(db,pid,prompt);key=round;space="typedProposalReceipts";receipt=db.get(space,key);
        require(prior.value("typedProposalApplied").toBool()&&receipt.value("referenceAnchor").toObject().value("targetId")==target&&
            db.applied("typed-proposal/"+round)&&db.hasSingleActiveAIRoundEdit(pid,round),"actual confirmed atomic applied record");
    }else{
        qputenv("ANTCUT_STRUCTURED_INTENT_ENABLE","0");s->setActiveConnectionId("local");
        const auto prompt=QStringLiteral("把第2段视频的原声音量调到60%");
        require(s->send(prompt),s->error());waitFor([&]{return terminal(jobFor(db,pid,prompt))&&!s->busy();},"actual typed first gain");
        prior=jobFor(db,pid,prompt);round=prior.value("id").toString();const auto sid=prior.value("commands").toArray().first().toObject().value("stepId").toString();
        key=round+"/"+sid;space="typedIntentReceipts";receipt=db.get(space,key);
        require(prior.value("typedIntentAccepted").toBool()&&db.applied(key)&&db.applied("delta/"+pid+"/"+key)&&
            db.hasSingleActiveAIRoundEdit(pid,round)&&receipt.value("after_hash")==TypedIntent::fingerprint(db.get("documents",pid)),"actual typed atomic applied receipt");
    }
    const auto committed=db.get("documents",pid);const auto proof=PriorReference::bind(db,prior,committed);
    require(prior.value("status")=="completed"&&proof.value("targetId")==target&&proof.value("proofHash").toString().size()==64&&
        ScopeEvidence::referenceRow(committed,target).value("volume")==gain,"actual active single-target proof");
    retain(tmp.path(),"prior.json",{{"job",prior},{"receipt",receipt},{"proof",proof},{"document",committed}});
    // A fresh legacy scope may use this fully verified typed locator, not
    // a missing stamp or an unchecked mix of legacy and typed proofs.
    const auto futureId=newId(),futureTurn=newId();
    QJsonObject freshScopeBasis{{"projectId",pid},{"referenceKind","verified_prior"},{"referenceTarget",target},{"typedPriorProof",proof}};
    QJsonObject next{{"id",futureId},{"messageId",futureTurn},{"scope",pid},{"projectId",pid},{"prompt","把刚才那个视频的原声减半"},{"scopeAtSend",freshScopeBasis}};
    require(PriorReference::scopedCurrent(db,next,committed)&&!PriorReference::basisCurrent(db,{}),"typed locator valid and missing basis denied");
    auto mixed=freshScopeBasis;mixed["referencePriorProof"]=QJsonObject{};next["scopeAtSend"]=mixed;
    require(!PriorReference::scopedCurrent(db,next,committed),"mixed typed and legacy prior proof rejected");
    freshScopeBasis.remove("typedPriorProof");next["scopeAtSend"]=freshScopeBasis;
    require(!PriorReference::scopedCurrent(db,next,committed),"old unstamped reference cannot establish locator");
    if(retired||redo){
        s->undoRound();require(!db.hasSingleActiveAIRoundEdit(pid,round),"actual prior round undo");
        if(retired)s->perform("volume",{{"clipId",target},{"volume",gain}});else s->redo();
        require(ScopeEvidence::referenceRow(db.get("documents",pid),target)==ScopeEvidence::referenceRow(committed,target)&&
            db.hasSingleActiveAIRoundEdit(pid,round)==redo,"same row bytes do not revive retired history");
    }
    const auto basisKey=prior.value("typedIntentKey").toString();
    const auto priorBasis=db.get("typedIntentBases",basisKey);
    if(mode=="typed-active"){
        // Legitimate old compact v1 without a reference anchor can still
        // prove only a byte-equivalent committed document plus real journal.
        auto old=priorBasis;old.remove("referenceAnchor");db.put("typedIntentBases",basisKey,old);
        require(PriorReference::bind(db,prior,committed).value("targetId")==target,"exact old compact basis compatibility");
        db.put("typedIntentBases",basisKey,priorBasis);
    }
    if(replaced){auto bad=priorBasis;bad["prompt"]=QStringLiteral("different completed owner");db.put("typedIntentBases",basisKey,bad);}
    if(retiredRow){
        // Isolated SQLite corruption fixture only; no real user library.
        sqlite3*raw=nullptr;const auto file=QDir(dir).filePath("library.sqlite3").toUtf8();
        const auto rc=sqlite3_open_v2(file.constData(),&raw,SQLITE_OPEN_READWRITE|SQLITE_OPEN_FULLMUTEX,nullptr);
        std::unique_ptr<sqlite3,decltype(&sqlite3_close)> con(raw,&sqlite3_close);
        require(rc==SQLITE_OK,"open synthetic fault db");sqlite3_busy_timeout(con.get(),5000);
        sqlite3_stmt*stmt=nullptr;require(sqlite3_prepare_v2(con.get(),"UPDATE edits SET retired=1 WHERE project=? AND roundid=? AND undone=0",-1,&stmt,nullptr)==SQLITE_OK,"prepare synthetic retirement mismatch");
        std::unique_ptr<sqlite3_stmt,decltype(&sqlite3_finalize)> q(stmt,&sqlite3_finalize);
        const auto pk=pid.toUtf8(),rk=round.toUtf8();sqlite3_bind_text(q.get(),1,pk.constData(),pk.size(),SQLITE_TRANSIENT);sqlite3_bind_text(q.get(),2,rk.constData(),rk.size(),SQLITE_TRANSIENT);
        require(sqlite3_step(q.get())==SQLITE_DONE&&sqlite3_changes(con.get())==1&&!db.hasSingleActiveAIRoundEdit(pid,round),"retired and active inconsistency rejected");
    }
    s->perform("volume",{{"clipId",peer},{"volume",.82}});
    const auto beforeCold=db.get("documents",pid);
    require(PriorReference::bind(db,prior,beforeCold).isEmpty()==(retired||replaced||retiredRow),"current history locator independent from peer write");
    s.reset();media.reset();media=std::make_unique<MediaEngine>();s=std::make_unique<Studio>(dir,media.get());s->openProject(pid);s->resumeAfterOpen();
    waitFor([&]{return s->projectId()==pid&&!s->busy();},"actual cold typed reopen");
    const auto before=db.get("documents",pid);
    require(ScopeEvidence::snapshotHash(before)==ScopeEvidence::snapshotHash(beforeCold),
            "cold open may update only openedAt; every edit field unchanged");
    const QString owner="把刚才那个视频的原声减半";const auto posted=ep.posts.size();
    qputenv("ANTCUT_STRUCTURED_INTENT_ENABLE",late?"1":"0");s->setActiveConnectionId(late?"typed-prior":"local");s->setSelectedClipId(peer);
    QPointer<QTcpSocket> held;Capture selected;
    ep.received=[&](const Capture&c,QTcpSocket*sock){require(late&&!held&&!c.rawBody.contains("typedPriorProof")&&
        !c.rawBody.contains("proofHash")&&!c.rawBody.contains(round.toUtf8())&&c.images.isEmpty(),"no private historical receipt in real provider payload");
        held=sock;selected=c;};
    require(s->send(owner),s->error());waitFor([&]{return held||!ep.error.isEmpty()||terminal(jobFor(db,pid,owner));},"actual new historical owner admission");
    if(late){
        require(held&&ep.error.isEmpty(),"actual historical typed proposal held");
        if(basisLate){auto bad=priorBasis;bad["projectId"]=QStringLiteral("different-project");db.put("typedIntentBases",basisKey,bad);}
        else if(missing){const auto second=jobFor(db,pid,owner);db.erase("typedIntentBases",second.value("typedIntentKey").toString());}
        else {auto bad=receipt;bad[confirmed?"afterHash":"after_hash"]=QString(64,'0');db.put(space,key,bad);}
        candidate(selected,held,owner,target,gain/2);
        waitFor([&]{return terminal(jobFor(db,pid,owner));},"actual late stale proof terminal");
    }
    const auto result=db.get("documents",pid),second=jobFor(db,pid,owner);
    retain(tmp.path(),"result.json",{{"before",before},{"after",result},{"job",second}});
    if(retired||late||replaced||retiredRow){
        require(second.value("status")!="completed"&&result==before&&!db.hasRoundEdits(pid,second.value("id").toString()),"retired/stale actual typed history never writes");
    }else{
        auto expected=ScopeEvidence::referenceRow(before,target);expected["volume"]=gain/2;
        require(second.value("status")=="completed"&&second.value("typedIntentAccepted").toBool()&&
            db.hasSingleActiveAIRoundEdit(pid,second.value("id").toString())&&
            ScopeEvidence::referenceRow(result,target)==expected&&ScopeEvidence::referenceRow(before,peer)==ScopeEvidence::referenceRow(result,peer)&&
            result.value("assets")==before.value("assets"),"native typed active prior edits exact current target");
        s->undoRound();require(db.get("documents",pid).value("clips")==before.value("clips"),"actual new undo");
        s->redo();require(db.get("documents",pid).value("clips")==result.value("clips"),"actual new redo");
    }
    require(hash(a)==ah&&hash(b)==bh&&ep.error.isEmpty()&&ep.posts.size()==posted+(late?1:0),"source bytes and expected external scope");
    std::cerr<<"TYPED_PRIOR_ACTIVE "<<mode.toStdString()<<" PASS\n";
}
}
int main(int argc,char**argv){
    QGuiApplication app(argc,argv);app.setQuitOnLastWindowClosed(false);
    for(auto k:{"ANTCUT_CREATIVE_DRAFT_ENABLE","ANTCUT_CLAUSE_AUTHORITY_ENABLE","ANTCUT_OWNER_ROUTE_ENABLE"})qputenv(k,"0");
    qputenv("ANTCUT_TYPED_INTENT_ENABLE","1");qputenv("ANTCUT_TYPED_SESSION_ENABLE","1");
    QTemporaryDir base;const auto root=qEnvironmentVariable("ANTCUT_TYPED_PRIOR_CAPTURE_DIR",base.path());
    try{require(QDir().mkpath(root),"capture");if(app.arguments().contains("--historical-conflict")){run(root,"typed-historical-conflict");return 0;}if(app.arguments().contains("--multi-redo")){run(root,"typed-multi-active");return 0;}for(const auto&m:QStringList{"typed-active","typed-retired","typed-redo","typed-late","confirmed-active","confirmed-retired","confirmed-redo","confirmed-late","typed-basis-replaced","typed-basis-late","typed-basis-missing","typed-retired-inconsistent","typed-multi-active"})run(root,m);return 0;}
    catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}
}
