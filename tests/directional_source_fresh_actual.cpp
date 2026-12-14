// New developer-only actual native directional source gate. No original
// directional_observation_actual assertions or defaults are changed.
#define main original_rebuild_main_for_directional_fresh
#include "provider_rebuild_actual.cpp"
#undef main
#include "directionalfreshproof.h"
#include "core/diagnostics.h"
#include <QCryptographicHash>
#include <QFile>
#include <QFileInfo>
#include <QDir>
#include <memory>
#include <sqlite3.h>

namespace {
QString bytesHash(const QString&p){QFile f(p);QCryptographicHash h(QCryptographicHash::Sha256);require(f.open(QIODevice::ReadOnly)&&h.addData(&f),"synthetic byte digest");return QString::fromLatin1(h.result().toHex());}
void saveEvidence(const QString&p,const QJsonObject&o){const auto b=QJsonDocument(o).toJson();QFile f(p);require(f.open(QIODevice::WriteOnly|QIODevice::NewOnly)&&f.write(b)==b.size(),"synthetic private evidence");}
QJsonArray phases(const QDir&logs,const QString&job){
    QJsonArray rows;
    for(const auto &name:logs.entryList({"*.log"},QDir::Files)){
        QFile f(logs.filePath(name));require(f.open(QIODevice::ReadOnly),"actual diagnostic log");
        while(!f.atEnd()){
            const auto row=QJsonDocument::fromJson(f.readLine()).object(),d=row.value("data").toObject();
            if(row.value("event")=="source.directional_fresh"&&d.value("jobId")==Diagnostics::id(job))rows.append(d);
        }
    }
    return rows;
}
bool hasPhase(const QJsonArray&rows,const QString&state,qint64 bytes=-1){
    for(auto v:rows){const auto x=v.toObject();if(x.value("state")==state&&x.value("sourceCount")==1&&
        (bytes<0||x.value("bytesRead")==bytes))return true;}
    return false;
}
bool hasPartial(const QJsonArray&rows,const QString&state,qint64 total){
    for(auto v:rows){const auto r=v.toObject();const auto n=r.value("bytesRead").toInteger(-1);
        if(r.value("state")==state&&r.value("sourceCount")==1&&r.value("expectedBytes")==total&&n>0&&n<total)return true;}
    return false;
}
void appendLargeFreeAtom(const QString&path){
    // Valid MP4 free atom, not malformed trailing garbage. Sparse extension
    // leaves the video's original sample tables and duration untouched.
    constexpr quint32 padding=512u*1024u*1024u;
    const char box[8]={char(padding>>24),char(padding>>16),char(padding>>8),char(padding),'f','r','e','e'};
    QFile f(path);require(f.open(QIODevice::ReadWrite),"synthetic large valid MP4");
    const auto old=f.size();require(f.seek(old)&&f.write(box,8)==8&&f.resize(old+padding),"actual sparse free atom");
}
void failReadyTransaction(const QString&store,const QString&jid){
    // Actual SQLite failure, not a simulated callback return. This aborts
    // ONLY the proof-stage -> ready-stage update for the synthetic job;
    // terminal failure recovery remains available.
    sqlite3 *raw=nullptr;const auto path=QDir(store).filePath("library.sqlite3").toUtf8();
    const int opened=sqlite3_open_v2(path.constData(),&raw,SQLITE_OPEN_READWRITE|SQLITE_OPEN_FULLMUTEX,nullptr);
    std::unique_ptr<sqlite3,decltype(&sqlite3_close)> db(raw,&sqlite3_close);
    require(opened==SQLITE_OK,"open private test SQLite");
    const auto sql=QStringLiteral("CREATE TRIGGER reject_directional_ready BEFORE UPDATE ON items "
        "WHEN NEW.space='jobs' AND NEW.id='%1' AND json_extract(CAST(OLD.body AS TEXT),'$.stage')='directional_fresh_proof' "
        "AND json_extract(CAST(NEW.body AS TEXT),'$.stage')='execute' "
        "BEGIN SELECT RAISE(ABORT,'synthetic ready transaction rejection'); END;").arg(jid).toUtf8();
    require(sqlite3_exec(db.get(),sql.constData(),nullptr,nullptr,nullptr)==SQLITE_OK,"install private fault trigger");
}
void actual(){
    const auto root=qEnvironmentVariable("ANTCUT_DIRECTIONAL_FRESH_CAPTURE_DIR");
    require(!root.isEmpty()&&QDir().mkpath(root),"explicit isolated output root");
    QTemporaryDir tmp(QDir(root).filePath("fresh-native-XXXXXX"));require(tmp.isValid(),"synthetic scratch");tmp.setAutoRemove(false);
    const QDir logs(tmp.filePath("logs"));Diagnostics::Session diagnostics(logs.path());
    const auto blue=video(tmp,"PRIVACY_FRESH_PEER.mp4","blue"),green=video(tmp,"PRIVACY_FRESH_PEER2.mp4","green");
    const auto blueHash=bytesHash(blue),greenHash=bytesHash(green);
    for(const auto&mode:QStringList{"off-positive","positive","wrong-target","extra-command","bad-digest","same-rev-drift",
         "same-size-mtime","replace-before-worker","cancel-start","cancel-ready","cancel-selection","cancel-after-commit","switch-away-back","cold-start","cold-ready",
        "cancel-mid","switch-mid","exit-mid","callback-store-error",
        "committed-replay","missing-receipt-replay"}){
        qputenv("ANTCUT_DIRECTIONAL_SOURCE_FRESH_ENABLE",mode=="off-positive"?"0":"1");
        const auto red=video(tmp,"PRIVACY_FRESH_TARGET_"+mode+".mp4","red");
        const bool mid=mode=="cancel-mid"||mode=="switch-mid"||mode=="exit-mid";
        if(mid)appendLargeFreeAtom(red);
        const auto targetSha=bytesHash(red);const auto targetSize=QFileInfo(red).size();
        const auto store=tmp.filePath("store-"+mode);require(QDir().mkpath(store),"isolated mode store");
        QString pid,wanted,peerRow,jid,sid;QJsonObject before,expected,terminalDoc,terminalJob,committedReceipt;
        QJsonObject coldJob,coldHead,coldOwner,coldDoc,coldData;QString coldDataRef;
        bool sawProof=false,ready=false,acted=false;QString fixtureError;
        const QString owner="第一段太长了，节奏快一点";
        {
            MediaEngine media;auto host=std::make_unique<Studio>(store,&media);Studio&studio=*host;Store db(store);Loopback ep;
            require(studio.saveConnection({{"id","fresh-loop"},{"name","synthetic loopback"},{"kind","api"},{"model","fresh-fixture"},
                {"vision",false},{"visionAuto",false},{"endpoint",ep.url()}}),studio.error());
            studio.newProject("Synthetic fresh target");pid=studio.projectId();studio.setActiveConnectionId("fresh-loop");
            studio.importUrls({QUrl::fromLocalFile(red),QUrl::fromLocalFile(blue),QUrl::fromLocalFile(green)});
            waitFor([&]{return studio.timelineClips().size()==3&&!studio.busy();},"actual three placed synthetic imports");
            const auto init=db.get("documents",pid);const auto rows=init.value("clips").toArray();
            wanted=rows.first().toObject().value("id").toString();peerRow=rows.at(1).toObject().value("id").toString();
            studio.perform("trim",{{"clipId",wanted},{"inMs",100},{"durationMs",1900}});
            studio.perform("subtitle",{{"text","PRIVACY_FRESH_OTHER_CAPTION"},{"startMs",2300},{"durationMs",500}});
            QString secondPid;QJsonObject secondBefore;
            if(mode=="switch-away-back"||mode=="switch-mid"){
                studio.newProject("Synthetic other project");secondPid=studio.projectId();secondBefore=db.get("documents",secondPid);
                studio.openProject(pid);
            }
            studio.setSelectedClipId(peerRow);
            before=db.get("documents",pid);expected=before;
            const auto wantedRow=ScopeEvidence::referenceRow(before,wanted);
            const auto aid=wantedRow.value("assetId").toString();
            QTcpSocket*held=nullptr;QString alias;
            ep.received=[&](const Capture&c,QTcpSocket*s){
                require(!held&&ep.posts.size()==1,"one actual isolated planning request");
                require(c.images.isEmpty()&&!containsPrivate(c.context)&&!c.rawBody.contains("directionalFresh")&&
                    !c.rawBody.contains("directionalSourceProof")&&!c.rawBody.contains("objectStamp")&&!c.rawBody.contains(targetSha.toUtf8()),
                    "no private fresh proof on provider wire");
                const auto project=c.context.value("project").toObject();
                const auto clips=project.value("clips").toArray(),assets=project.value("assets").toArray(),refs=c.context.value("analysis").toArray();
                require(clips.size()==1&&assets.size()==1&&refs.size()==1&&clips.first().toObject().value("id")==wanted&&
                    assets.first().toObject().value("id")==aid,"actual target only projection");
                alias=clips.first().toObject().value("editRef").toString(wanted);held=s;
            };
            require(studio.send(owner),studio.error());
            waitFor([&]{return held||!ep.error.isEmpty()||terminal(jobFor(db,pid,owner));},"held actual bounded native plan",120000);
            require(held&&ep.error.isEmpty(),ep.error.isEmpty()?"actual plan missing":ep.error);
            auto pending=jobFor(db,pid,owner);jid=pending.value("id").toString();
            require(pending.value("analysis").toArray().size()==1,"one persisted actual observation");
            const auto originalRef=pending.value("analysis").toArray().first().toObject();
            require(originalRef.value("assetId")==aid&&originalRef.value("contentId")==targetSha,"observed actual original SHA");
            if(mode=="bad-digest"){
                // Simulate a corrupt persisted observation identity with
                // unchanged actual path/signature. This must reach the fresh
                // native hash and fail on bytes, not merely metadata drift.
                auto corrupt=originalRef;corrupt["contentId"]=QString(64,'0');pending["analysis"]=QJsonArray{corrupt};
                db.put("jobs",jid,pending);
            }
            auto cloneCold=[&](const QJsonObject&j){
                coldJob=j;coldHead=db.get("jobHeads",jid);coldOwner=db.get("chat/"+pid,j.value("messageId").toString());
                coldDoc=db.get("documents",pid);
                coldDataRef=j.value("analysis").toArray().first().toObject().value("ref").toString();
                coldData=db.get(SourceAnalysis::dataSpace,coldDataRef);
            };
            QObject::connect(&studio,&Studio::jobsChanged,&studio,[&]{
                // A synchronous injected-fixture assertion must not be
                // mistaken for the product's callback failure. Preserve it
                // independently of the host's exception boundary.
                if(!fixtureError.isEmpty())return;
                try{
                const auto j=db.get("jobs",jid);
                if(j.value("status")!="running"||j.value("directionalFreshRequired")!=true)return;
                if(j.value("stage")=="directional_fresh_proof"){
                    sawProof=true;
                    if(!acted&&mode=="callback-store-error"){acted=true;failReadyTransaction(store,jid);}
                    if(!acted&&(mode=="cancel-start"||mode=="switch-away-back"||mode=="cold-start"||mode=="replace-before-worker")){
                        acted=true;
                        if(mode=="switch-away-back"){studio.openProject(secondPid);studio.openProject(pid);}
                        else if(mode=="replace-before-worker"){
                            const auto stamp=ProposalSourceProof::nativeFileStamp(red);
                            const auto mtime=QFileInfo(red).lastModified();
                            const auto moved=red+".original";
                            require(QFile::rename(red,moved)&&QFile::copy(moved,red),"actual path replacement after host admission before worker");
                            QFile restored(red);require(restored.open(QIODevice::ReadWrite)&&restored.setFileTime(mtime,QFileDevice::FileModificationTime),"restore replacement mtime");
                            restored.close();
                            require(QFileInfo(red).size()==targetSize&&QFileInfo(red).lastModified().toMSecsSinceEpoch()==mtime.toMSecsSinceEpoch()&&
                                bytesHash(red)==targetSha&&ProposalSourceProof::nativeFileStamp(red)!=stamp,"actual different native object, same bytes/size/mtime");
                        }else{if(mode=="cold-start")cloneCold(j);studio.cancelJob(jid);}
                    }
                    return;
                }
                if(j.value("stage")!="execute"||!sawProof)return;
                ready=true;
                if(acted)return;
                if(mode=="cancel-selection"){studio.setSelectedClipId(peerRow);return;}
                if(mode=="cancel-ready"||mode=="cold-ready"){
                    acted=true;if(mode=="cold-ready")cloneCold(j);studio.cancelJob(jid);
                }else if(mode=="same-rev-drift"){
                    acted=true;
                    auto rows=expected.value("clips").toArray();auto peer=rows.at(1).toObject();
                    peer["volume"]=.61;rows.replace(1,peer);expected["clips"]=rows;
                    db.saveDocument(expected);
                }else if(mode=="same-size-mtime"){
                    acted=true;
                    const auto mtime=QFileInfo(red).lastModified();
                    const auto native=ProposalSourceProof::nativeFileStamp(red);
                    QThread::msleep(5);
                    QFile f(red);require(f.open(QIODevice::ReadWrite),"synthetic target rewrite");
                    const auto first=f.read(1);require(first.size()==1&&f.seek(0),"first target byte");
                    const char altered=char(first[0]^1);
                    require(f.write(&altered,1)==1&&f.flush()&&f.setFileTime(mtime,QFileDevice::FileModificationTime),"same-size/mtime rewrite");
                    f.close();
                    require(QFileInfo(red).size()==targetSize&&QFileInfo(red).lastModified().toMSecsSinceEpoch()==mtime.toMSecsSinceEpoch()&&
                        ProposalSourceProof::nativeFileStamp(red)!=native&&bytesHash(red)!=targetSha,"actual synthetic source changed after proof");
                }
                }catch(const std::exception&e){fixtureError=QString::fromUtf8(e.what());studio.cancelJob(jid);}
            });
            QObject::connect(&studio,&Studio::selectionChanged,&studio,[&]{
                if(mode=="cancel-selection"&&ready&&!acted&&studio.selectedClipId()==wanted){acted=true;studio.cancelJob(jid);}
            });
            QObject::connect(&studio,&Studio::projectChanged,&studio,[&]{
                if(!fixtureError.isEmpty())return;
                try{
                if(mode!="cancel-after-commit"||acted||!ready||!db.hasRoundEdits(pid,jid))return;
                const auto j=db.get("jobs",jid);
                if(j.value("status")!="running")return;
                const auto cmds=j.value("commands").toArray();require(cmds.size()==1,"one live actual command");
                const auto cmd=cmds.first().toObject();
                const auto step=jid+"/"+cmd.value("stepId").toString();
                const auto receipt=db.get("scopedWriteReceipts",step),actual=db.get("documents",pid);
                require(db.applied(step)&&db.applied("delta/"+pid+"/"+step)&&
                    DirectionalFreshProof::receiptMatches(j,cmd,receipt)&&receipt.value("afterHash")==ScopeEvidence::snapshotHash(actual),
                    "synchronous projectChanged observes actual already committed source proof and delta");
                acted=true;studio.cancelJob(jid);
                }catch(const std::exception&e){fixtureError=QString::fromUtf8(e.what());studio.cancelJob(jid);}
            });
            QJsonArray commands{QJsonObject{{"type","trim"},{"clipId",mode=="wrong-target"?peerRow:alias},{"inMs",300},{"durationMs",1000}}};
            if(mode=="extra-command")commands.append(QJsonObject{{"type","remove"},{"clipId",peerRow}});
            Loopback::answer(held,{{"reply","candidate"},{"commands",commands}});
            if(mid){
                waitFor([&]{return hasPartial(phases(logs,jid),"reading",targetSize)||terminal(jobFor(db,pid,owner));},
                    "actual Studio worker must be inside partial source read",120000);
                require(fixtureError.isEmpty(),fixtureError);
                require(hasPartial(phases(logs,jid),"reading",targetSize)&&!terminal(jobFor(db,pid,owner))&&
                    db.get("jobs",jid).value("stage")=="directional_fresh_proof","real partial worker observed, not pre-launch");
                acted=true;
                if(mode=="cancel-mid")studio.cancelJob(jid);
                else if(mode=="switch-mid"){studio.openProject(secondPid);studio.openProject(pid);}
                else{
                    // Actually destroy this Studio host while the existing
                    // QtConcurrent worker is reading. Only worker-owned
                    // immutable descriptors/monitor can remain afterward.
                    host.reset();
                }
                waitFor([&]{const auto rows=phases(logs,jid);
                    return hasPartial(rows,"worker_cancelled",targetSize)&&
                        (mode=="exit-mid"||hasPartial(rows,"discarded",targetSize));},"actual partial cancellation and late-result discard",120000);
            }
            if(mode=="exit-mid"){
                terminalJob=db.get("jobs",jid);terminalDoc=db.get("documents",pid);
                require(terminalJob.value("status")=="running"&&terminalJob.value("stage")=="directional_fresh_proof"&&
                    !db.hasRoundEdits(pid,jid)&&db.list("scopedWriteReceipts").isEmpty()&&terminalDoc==before&&ep.posts.size()==1,
                    "actual destroyed host left persisted interrupted proof, no native write");
                saveEvidence(tmp.filePath(mode+"-interrupted.json"),{{"job",terminalJob},{"before",before},{"after",terminalDoc},{"nativePhases",phases(logs,jid)}});
            }else{
                waitFor([&]{return terminal(jobFor(db,pid,owner));},"actual fresh-proof terminal",120000);
                require(fixtureError.isEmpty(),fixtureError);
                terminalJob=jobFor(db,pid,owner);terminalDoc=db.get("documents",pid);
                const auto actualPhases=phases(logs,jid);
                saveEvidence(tmp.filePath(mode+"-proof.json"),{{"job",terminalJob},{"before",before},{"after",terminalDoc},{"nativePhases",actualPhases}});
                require(ep.posts.size()==1,"no second/broad provider call after source proof");
                const bool off=mode=="off-positive",cancelSaved=mode=="cancel-after-commit";
                const bool positive=off||cancelSaved||QStringList{"positive","committed-replay","missing-receipt-replay"}.contains(mode);
                if(positive){
                    if(cancelSaved)require(acted&&terminalJob.value("status")=="cancelled"&&terminalJob.value("outcomePartial")==true&&
                        terminalJob.value("outcomeNotVerified")==true&&!terminalJob.value("outcomeVerified").toBool()&&
                        terminalJob.value("phase")=="已取消，草稿已保存","postcommit cancel truthfully retains actual save");
                    else require(terminalJob.value("status")=="completed","actual directional positive completed");
                    if(off)require(!sawProof&&!ready&&actualPhases.isEmpty()&&!terminalJob.contains("directionalFreshRequired"),"flag OFF keeps original route");
                    else require(sawProof&&ready&&hasPhase(actualPhases,"verified",targetSize),"actual full target bytes read");
                    require(terminalDoc.value("assets")==before.value("assets")&&terminalDoc.value("revision").toInteger()==before.value("revision").toInteger()+1,
                        "one native committed revision");
                    const auto afterRow=ScopeEvidence::referenceRow(terminalDoc,wanted);
                    require(afterRow.value("inMs")==300&&afterRow.value("durationMs")==1000&&afterRow.value("startMs")==wantedRow.value("startMs"),"actual bounded trim");
                    for(auto v:before.value("clips").toArray()){const auto c=v.toObject();if(c.value("id")!=wanted)
                        require(ScopeEvidence::referenceRow(terminalDoc,c.value("id").toString())==c,"all peer rows unchanged");}
                    const auto nativeCmd=terminalJob.value("commands").toArray().first().toObject();sid=nativeCmd.value("stepId").toString();
                    committedReceipt=db.get("scopedWriteReceipts",jid+"/"+sid);
                    const auto fresh=committedReceipt.value("directionalSourceProof").toObject();
                    require(committedReceipt.value("afterHash")==ScopeEvidence::snapshotHash(terminalDoc)&&
                        db.applied("delta/"+pid+"/"+jid+"/"+sid)&&db.hasRoundEdits(pid,jid),"original native delta/history/receipt");
                    if(off)require(!committedReceipt.contains("directionalSourceProof"),"flag OFF preserves receipt shape");
                    else require(DirectionalFreshProof::receiptMatches(terminalJob,nativeCmd,committedReceipt)&&fresh.value("sha256")==targetSha&&fresh.value("bytes")==targetSize&&
                        !fresh.contains("path")&&!fresh.contains("objectStamp"),"actual same transaction source proof");
                    saveEvidence(tmp.filePath(mode+"-receipt.json"),committedReceipt);
                    if(cancelSaved){
                        studio.retryJob(jid);
                        require(!studio.error().isEmpty()&&db.get("jobs",jid).value("status")=="cancelled"&&
                            db.get("documents",pid)==terminalDoc&&db.get("scopedWriteReceipts",jid+"/"+sid)==committedReceipt&&ep.posts.size()==1,
                            "cancelled consumed permit cannot retry or write");
                    }else if(mode=="positive"||off){
                        studio.undo();require(db.get("documents",pid).value("clips")==before.value("clips"),"actual undo");
                        studio.redo();require(db.get("documents",pid).value("clips")==terminalDoc.value("clips"),"actual redo");
                    }else{
                        // Recreate a persisted interrupted execution cursor
                        // with the already committed journal; do not reapply.
                        auto interrupted=terminalJob;interrupted["status"]="running";interrupted["stage"]="execute";interrupted["index"]=0;
                        interrupted["activityStepId"]=sid;interrupted["stepStartRevision"]=committedReceipt.value("beforeRevision");
                        interrupted.remove("verifiedSteps");interrupted.remove("savedTimelineEdit");interrupted.remove("outcomeVerified");
                        auto head=db.get("jobHeads",jid);head["status"]="running";head["stage"]="execute";head["index"]=0;
                        db.put("jobs",jid,interrupted);db.put("jobHeads",jid,head);
                        if(mode=="missing-receipt-replay")db.erase("scopedWriteReceipts",jid+"/"+sid);
                    }
                }else{
                    const bool cancelled=mode.startsWith("cancel-")||mode.startsWith("cold-");
                    require(terminalJob.value("status")==QString(cancelled?"cancelled":"failed")&&
                        ScopeEvidence::snapshotHash(terminalDoc)==ScopeEvidence::snapshotHash(expected)&&!db.hasRoundEdits(pid,jid),
                        "negative leaves actual target/peers unchanged (manual drift preserved)");
                    require(db.list("scopedWriteReceipts").isEmpty(),"negative has no native proof/receipt");
                    for(auto v:terminalJob.value("commands").toArray()){
                        const auto s=v.toObject().value("stepId").toString();
                        require(!db.applied(jid+"/"+s)&&!db.applied("delta/"+pid+"/"+jid+"/"+s),"negative has no marker/delta");
                    }
                    if(mode=="bad-digest")require(sawProof&&hasPhase(actualPhases,"rejected",targetSize)&&!ready,"actual bytes mismatch rejects against corrupt identity");
                    if(mode=="wrong-target"||mode=="extra-command")require(!sawProof&&actualPhases.isEmpty(),"unauthorized candidate never hashes");
                    else if(mode!="bad-digest")require(acted&&sawProof,"actual injected lifecycle/source condition");
                    if(mode=="replace-before-worker")require(actualPhases.isEmpty()&&!ready,"admitted source path replacement prevents worker and zero proof");
                    if(mode=="callback-store-error")require(hasPhase(actualPhases,"verified",targetSize)&&hasPhase(actualPhases,"callback_error",targetSize)&&!ready,
                        "actual SQLite ready transaction abort contained by Qt callback, no write");
                    if(mid)require(hasPartial(actualPhases,"worker_cancelled",targetSize)&&hasPartial(actualPhases,"discarded",targetSize),"real partial worker and discarded callback");
                    if(mode=="switch-away-back"||mode=="switch-mid")require(ScopeEvidence::snapshotHash(db.get("documents",secondPid))==ScopeEvidence::snapshotHash(secondBefore),"other project untouched");
                }
            } // non-exit mode verified terminal path
            if(host)host.reset(); // disconnect signal captures before Store/Loopback destruction
        }
        if(mode=="exit-mid"){
            MediaEngine media;Studio reopened(store,&media);Store db(store);reopened.openProject(pid);reopened.resumeAfterOpen();
            waitFor([&]{return terminal(db.get("jobs",jid));},"actual reopened interrupted live worker must fail closed");
            require(db.get("jobs",jid).value("status")=="failed"&&!db.hasRoundEdits(pid,jid)&&db.list("scopedWriteReceipts").isEmpty()&&
                ScopeEvidence::snapshotHash(db.get("documents",pid))==ScopeEvidence::snapshotHash(before),"actual destroyed host cold fail closed");
            const auto rows=phases(logs,jid);int started=0;for(auto v:rows)if(v.toObject().value("state")=="started")++started;
            require(started==1&&hasPartial(rows,"worker_cancelled",targetSize),"actual cold reopen never rehashes interrupted permit");
            saveEvidence(tmp.filePath(mode+"-cold.json"),{{"job",db.get("jobs",jid)},{"nativePhases",rows}});
        }
        if(mode=="positive"||mode=="off-positive"||mode=="cancel-after-commit"||mode.endsWith("-replay")){
            MediaEngine reopenedMedia;Studio reopened(store,&reopenedMedia);Store db(store);
            reopened.openProject(pid);
            if(mode=="positive"||mode=="off-positive")require(db.get("documents",pid).value("clips")==terminalDoc.value("clips"),"actual cold reopen after undo/redo");
            else if(mode=="cancel-after-commit"){
                const auto retained=ScopeEvidence::snapshotHash(db.get("documents",pid));
                const auto history=db.history(pid,100,true);
                reopened.resumeAfterOpen();QCoreApplication::processEvents(QEventLoop::AllEvents,20);
                require(db.get("jobs",jid).value("status")=="cancelled"&&db.get("jobs",jid).value("outcomePartial")==true&&
                    ScopeEvidence::snapshotHash(db.get("documents",pid))==retained&&retained==ScopeEvidence::snapshotHash(terminalDoc)&&
                    db.history(pid,100,true)==history&&db.get("scopedWriteReceipts",jid+"/"+sid)==committedReceipt,"cold cancellation retains exactly one native save");
                int started=0;for(auto v:phases(logs,jid))if(v.toObject().value("state")=="started")++started;
                require(started==1,"cold cancelled cursor does not rehash");
            }else{
                const auto history=db.history(pid,100,true);
                reopened.resumeAfterOpen();
                waitFor([&]{return terminal(db.get("jobs",jid));},"actual cold committed-cursor result");
                const auto result=db.get("jobs",jid);
                require(result.value("status")==QString(mode=="committed-replay"?"completed":"failed")&&
                    ScopeEvidence::snapshotHash(db.get("documents",pid))==ScopeEvidence::snapshotHash(terminalDoc)&&
                    db.history(pid,100,true)==history&&db.applied("delta/"+pid+"/"+jid+"/"+sid),
                    "cold committed receipt readback only, never another write");
                require(db.get("scopedWriteReceipts",jid+"/"+sid)==(mode=="committed-replay"?committedReceipt:QJsonObject{}),"cold never recreates missing receipt");
                const auto rows=phases(logs,jid);
                int started=0;for(auto v:rows)if(v.toObject().value("state")=="started")++started;
                require(started==1,"cold committed cursor never rehashes");saveEvidence(tmp.filePath(mode+"-cold.json"),{{"job",result},{"nativePhases",rows}});
            }
        }
        if(mode.startsWith("cold-")){
            // Freeze actual persisted prewrite state and reopen it in a
            // separate process-local Studio host, without receipt or permit.
            require(!coldJob.isEmpty()&&!coldHead.isEmpty()&&!coldOwner.isEmpty()&&!coldDoc.isEmpty(),"actual cold snapshot captured");
            const auto coldPath=tmp.filePath(mode+"-reopen");require(QDir().mkpath(coldPath),"cold separate store");
            {Store db(coldPath);db.saveDocument(coldDoc);db.put("jobs",jid,coldJob);db.put("jobHeads",jid,coldHead);
                db.put("chat/"+pid,coldOwner.value("id").toString(),coldOwner);db.put(SourceAnalysis::dataSpace,coldDataRef,coldData);}
            MediaEngine media;Studio cold(coldPath,&media);Store db(coldPath);
            cold.openProject(pid);const auto phaseCount=phases(logs,jid).size();cold.resumeAfterOpen();
            waitFor([&]{return terminal(db.get("jobs",jid));},"actual cold unconsumed proof blocked");
            require(db.get("jobs",jid).value("status")=="failed"&&!db.hasRoundEdits(pid,jid)&&
                ScopeEvidence::snapshotHash(db.get("documents",pid))==ScopeEvidence::snapshotHash(coldDoc)&&db.list("scopedWriteReceipts").isEmpty(),
                "cold unconsumed permit cannot authorize write or receipt");
            const auto afterPhases=phases(logs,jid);int started=0;for(qsizetype i=phaseCount;i<afterPhases.size();++i)
                if(afterPhases.at(i).toObject().value("state")=="started")++started;
            require(started==0,"cold unconsumed permit never rehashes");saveEvidence(tmp.filePath(mode+"-cold.json"),{{"job",db.get("jobs",jid)},{"nativePhases",afterPhases}});
        }
        require(bytesHash(blue)==blueHash&&bytesHash(green)==greenHash&&
            (mode=="same-size-mtime"?bytesHash(red)!=targetSha:bytesHash(red)==targetSha),"only synthetic deliberate corruption changes source bytes");
    }
    std::cout<<"actual directional whole-byte proof native gate complete: "<<tmp.path().toStdString()<<'\n';
}
}
int main(int argc,char**argv){
    QGuiApplication app(argc,argv);app.setQuitOnLastWindowClosed(false);
    for(auto k:{"ANTCUT_TYPED_INTENT_ENABLE","ANTCUT_STRUCTURED_INTENT_ENABLE","ANTCUT_CREATIVE_DRAFT_ENABLE","ANTCUT_CLAUSE_AUTHORITY_ENABLE","ANTCUT_OWNER_ROUTE_ENABLE"})qputenv(k,"0");
    qputenv("ANTCUT_DIRECTIONAL_SOURCE_FRESH_ENABLE","1");
    try{actual();return 0;}catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}
}
