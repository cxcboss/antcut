// Independently exercise current default native exact scope, not the old
// targetPilotEligible QML timing hook. No production hooks or old assertions changed.
#define main old_rebuild_fixture_main
#include "provider_rebuild_actual.cpp"
#undef main
#include "legacyscoped.h"
#include <QCryptographicHash>
#include <QFile>
#include <QDir>
#include <QSet>
#include <QMap>

namespace {
QString fileSha(const QString &path){
    QFile f(path);require(f.open(QIODevice::ReadOnly),"read private synthetic source");
    QCryptographicHash h(QCryptographicHash::Sha256);require(h.addData(&f),"hash private synthetic source");
    return QString::fromLatin1(h.result().toHex());
}
void capture(const QString &name,const QJsonObject &o){
    const auto root=qEnvironmentVariable("ANTCUT_LOCAL_EXACT_RACE_CAPTURE");
    if(root.isEmpty())return;
    QFile f(QDir(root).filePath(name+".json"));
    const auto bytes=QJsonDocument(o).toJson(QJsonDocument::Indented);
    require(f.open(QIODevice::WriteOnly|QIODevice::NewOnly)&&f.write(bytes)==bytes.size()&&f.flush(),"write private independent race evidence");
}
QSet<QString> knownJobs(Store &db){
    QSet<QString> ids;for(auto v:db.list("jobs"))ids.insert(v.toObject().value("id").toString());return ids;
}
struct SourceSet {QString first,second,third;QMap<QString,QString> sha;};
struct Case {
    QString name,prompt,operation,boundary,drift;
    int ordinal;
};
QJsonObject independentResult(QJsonObject before,const Case &c,const QString &target){
    auto rows=before.value("clips").toArray();const auto idx=indexOfId(rows,target);
    require(idx>=0,"known actual source row");
    if(c.operation=="remove")rows.removeAt(idx);
    else {
        auto row=rows.at(idx).toObject();
        require(row.value("durationMs").toInteger()==3000&&row.value("inMs").toInteger()==0,"independent 3s source geometry");
        row["inMs"]=1000;row["durationMs"]=2000;row["sourceDurationMs"]=2000;
        // Native legacy exact trim writes absent speed as explicit null, not
        // an independent retime. Retain every other row field exactly.
        if(!row.contains("speed"))row["speed"]=QJsonValue::Null;
        for(auto prefix:{QStringLiteral("fade"),QStringLiteral("audioFade")})
            if(row.contains(prefix+"InMs")||row.contains(prefix+"OutMs")){
                require(row.value(prefix+"InMs").toInteger()==0&&row.value(prefix+"OutMs").toInteger()==0,"fixture has no nonzero fade");
                row[prefix+"InMs"]=0;row[prefix+"OutMs"]=0;
            }
        rows[idx]=row;
    }
    before["clips"]=rows;return before;
}
void runCase(const QString &root,const SourceSet&src,const Case&c){
    MediaEngine media;Studio s(root,&media);Store db(root);
    s.newProject("synthetic protected other project");const auto peer=s.projectId();
    s.importUrls({QUrl::fromLocalFile(src.first)});
    waitFor([&]{return s.timelineClips().size()==1&&!s.busy();},"actual peer import",20000);
    s.newProject("synthetic exact native target");const auto pid=s.projectId();
    s.setActiveConnectionId("local");
    s.importUrls({QUrl::fromLocalFile(src.first),QUrl::fromLocalFile(src.second),QUrl::fromLocalFile(src.third)});
    waitFor([&]{return s.timelineClips().size()==3&&!s.busy();},"actual three native imports",20000);
    s.perform("subtitle",{{"text","Protected independent caption"},{"startMs",100},{"durationMs",800}});
    s.perform("addMarker",{{"atMs",2300},{"name","Protected independent marker"}});
    const auto before=db.get("documents",pid),peerBefore=db.get("documents",peer);
    const auto sourceRows=before.value("clips").toArray();QStringList videoIds;
    for(auto v:sourceRows){const auto row=v.toObject();if(row.value("track")=="video")videoIds.append(row.value("id").toString());}
    require(videoIds.size()==3&&videoIds.at(0)!=videoIds.at(1)&&videoIds.at(1)!=videoIds.at(2),"three distinct actual ordered video rows");
    const auto target=videoIds.at(c.ordinal-1),protectedRow=videoIds.at(0);
    s.setClipSelection({protectedRow},protectedRow);
    const auto originalHistory=db.history(pid,100,true),peerHistory=db.history(peer,100,true);
    const auto originalReceipts=db.list("scopedWriteReceipts");const auto known=knownJobs(db);
    const auto baseline=db.get("documents",pid);
    require(ScopeEvidence::snapshotHash(baseline)==ScopeEvidence::snapshotHash(before),"selection must not change persisted edit snapshot");
    bool armed=true,witness=false;int injections=0;QString injectError,jobId;
    QJsonObject witnessedJob,externalBefore,externalAfter;
    // Qt direct same-thread signal is emitted AFTER updateJob's Store
    // transaction. pump() has not yet called queueAdvance for prepare, and
    // acceptCommands has not yet scheduled the 40 ms execute callback.
    const auto listener=QObject::connect(&s,&Studio::jobsChanged,&s,[&]{
        if(!armed||witness||c.boundary.isEmpty())return;
        try{
            Store writer(root);
            for(auto v:writer.list("jobs")){
                const auto j=v.toObject();const auto jid=j.value("id").toString();
                if(known.contains(jid)||j.value("projectId")!=pid||j.value("prompt")!=c.prompt||j.value("status")!="running"||j.value("stage")!=c.boundary)continue;
                const auto binding=j.value("scopeAtSend").toObject(),cmd=binding.value("exactLegacyPlan").toObject().value("command").toObject();
                require(j.value("connectionId")=="local"&&binding.value("exactLegacyRequired")==true&&
                    !j.value("targetPilotEligible").toBool()&&!j.contains("typedIntentKey")&&!j.contains("creativeIntentKey")&&
                    cmd.value("type")==c.operation&&cmd.value("clipId")==target&&
                    binding.value("revision")==baseline.value("revision")&&binding.value("snapshotHash")==ScopeEvidence::snapshotHash(baseline),
                    "actual default exact owner, not old pilot");
                if(c.boundary=="prepare"){
                    require(j.value("commands").toArray().isEmpty()&&!j.contains("scopeBoundSteps"),"pre-plan exact owner before accepted native command");
                }else{
                    const auto steps=j.value("scopeBoundSteps").toArray(),commands=j.value("commands").toArray();
                    require(c.boundary=="execute"&&j.value("index").toInt(-1)==0&&steps.size()==1&&commands.size()==1&&
                        steps.first().toObject().value("exactLegacy")==true&&steps.first().toObject().value("command")==cmd&&
                        j.value("singleTargetRevision")==baseline.value("revision")&&
                        steps.first().toObject().value("beforeSemanticHash")==ScopeEvidence::semanticHash(baseline),"pre-execute real accepted exact native step");
                    const auto key=jid+"/"+steps.first().toObject().value("stepId").toString();
                    require(!writer.applied(key)&&!writer.applied("delta/"+pid+"/"+key)&&writer.get("scopedWriteReceipts",key).isEmpty(),"real step not yet committed");
                }
                auto actual=writer.get("documents",pid);
                require(actual==baseline&&!writer.hasRoundEdits(pid,jid),"original exact public draft at genuine race window");
                witnessedJob=j;externalBefore=actual;
                if(c.drift=="revision"){
                    actual["revision"]=actual.value("revision").toInteger()+1;
                }else{
                    // Deliberate externally persisted document drift with the
                    // SAME revision. The guard must protect the entire draft,
                    // not only revision or the eventually removed/trimmed row.
                    auto rows=actual.value("clips").toArray();
                    const auto changedId=c.drift=="target-data"?target:protectedRow;
                    const auto at=indexOfId(rows,changedId);require(at>=0,"known external row");
                    auto row=rows.at(at).toObject();row["volume"]=.413;rows[at]=row;
                    actual["clips"]=rows;
                }
                writer.transaction([&]{require(writer.get("documents",pid)==baseline,"external writer sees exact pre-injection bytes");
                    writer.put("documents",pid,actual);});
                // Read back via a fresh independent Store so the witness
                // cannot be a stale read transaction or in-memory mutation.
                Store verify(root);
                externalAfter=verify.get("documents",pid);
                require(externalAfter==actual&&externalAfter!=externalBefore&&
                    !verify.hasRoundEdits(pid,jid),"external actual durable change witnessed before native write");
                jobId=jid;++injections;witness=true;
                return;
            }
        }catch(const std::exception &e){injectError=QString::fromUtf8(e.what());armed=false;}
    },Qt::DirectConnection);
    require(s.send(c.prompt),s.error());
    waitFor([&]{return terminal(jobFor(db,pid,c.prompt));},"exact local race terminal "+c.name,20000);
    armed=false;QObject::disconnect(listener);
    require(injectError.isEmpty(),injectError);
    Store finalDb(root);
    const auto done=jobFor(finalDb,pid,c.prompt),after=finalDb.get("documents",pid);
    const auto id=done.value("id").toString();
    require(!id.isEmpty()&&done.value("connectionId")=="local"&&!done.value("targetPilotEligible").toBool()&&
        done.value("scopeAtSend").toObject().value("exactLegacyRequired")==true,"real exact local terminal");
    capture(c.name,{{"before",baseline},{"witnessedJob",witnessedJob},{"externalBefore",externalBefore},{"externalAfter",externalAfter},
        {"witness",witness},{"injections",injections},{"terminalJob",done},{"actualAfter",after},{"peerBefore",peerBefore},
        {"peerAfter",finalDb.get("documents",peer)},{"receipts",finalDb.list("scopedWriteReceipts")}});
    require(finalDb.get("documents",peer)==peerBefore&&finalDb.history(peer,100,true)==peerHistory,"other project exact full document/history unchanged");
    for(auto i=src.sha.constBegin();i!=src.sha.constEnd();++i)require(fileSha(i.key())==i.value(),"all imported original source bytes unchanged");
    if(!c.boundary.isEmpty()){
        require(witness&&injections==1&&jobId==id&&externalAfter!=baseline,"real persistence injection reached exactly once");
        require(done.value("status")=="failed"&&done.value("outcomeNotVerified")==true&&!done.value("outcomePartial").toBool()&&
            !done.value("outcomeVerified").toBool()&&!done.value("error").toString().isEmpty()&&done.value("outputPath").toString().isEmpty(),
            "truthful stale terminal, no pretend success/partial/output");
        require(after==externalAfter&&finalDb.history(pid,100,true)==originalHistory&&
            finalDb.list("scopedWriteReceipts")==originalReceipts&&!finalDb.hasRoundEdits(pid,id),
            "no native write/receipt/history; exact external change retained");
        for(auto v:done.value("scopeBoundSteps").toArray()){
            const auto key=id+"/"+v.toObject().value("stepId").toString();
            require(!finalDb.applied(key)&&!finalDb.applied("delta/"+pid+"/"+key),"no applied step or delta marker");
        }
        std::cerr<<"LOCAL_EXACT_RACE "<<c.name.toStdString()<<" witness=1 terminal=failed zero-write exact-external-and-peer=1\n";
    }else{
        const auto steps=done.value("scopeBoundSteps").toArray();require(steps.size()==1,"one actual scoped native command");
        const auto step=steps.first().toObject();const auto key=id+"/"+step.value("stepId").toString();
        const auto receipt=finalDb.get("scopedWriteReceipts",key),expected=independentResult(baseline,c,target);
        require(done.value("status")=="completed"&&done.value("outcomeVerified")==true&&after.value("revision").toInteger()==baseline.value("revision").toInteger()+1&&
            step.value("exactLegacy")==true&&step.value("command").toObject().value("clipId")==target&&
            after.value("clips")==expected.value("clips")&&after.value("assets")==baseline.value("assets")&&
            ScopeEvidence::semanticHash(after)==ScopeEvidence::semanticHash(expected),"independent exact target and all peer fields");
        require(receipt.value("beforeHash")==ScopeEvidence::snapshotHash(baseline)&&receipt.value("afterHash")==ScopeEvidence::snapshotHash(after)&&
            finalDb.applied(key)&&finalDb.applied("delta/"+pid+"/"+key)&&finalDb.hasSingleActiveAIRoundEdit(pid,id),"single native committed receipt/delta/history");
        s.undo();Store undone(root);const auto restored=undone.get("documents",pid);
        require(restored.value("clips")==baseline.value("clips")&&restored.value("assets")==baseline.value("assets")&&
            ScopeEvidence::semanticHash(restored)==ScopeEvidence::semanticHash(baseline)&&!undone.hasActiveAIRoundEdits(pid,id,1),
            "one native undo restores exact original fields/row order");
        capture(c.name+"-undo",{{"restored",restored},{"receipt",receipt},{"history",undone.history(pid,100,true)}});
        require(undone.get("documents",peer)==peerBefore&&undone.history(peer,100,true)==peerHistory,"undo keeps other project exact");
        std::cerr<<"LOCAL_EXACT_POSITIVE "<<c.name.toStdString()<<" exact-native-receipt=1 undo=1\n";
    }
}
}
int main(int argc,char **argv){
    QGuiApplication app(argc,argv);app.setQuitOnLastWindowClosed(false);
    // Keep opt-in routes OFF, equivalent to ordinary default legacy local.
    for(auto f:{"ANTCUT_TYPED_INTENT_ENABLE","ANTCUT_STRUCTURED_INTENT_ENABLE","ANTCUT_OWNER_ROUTE_ENABLE","ANTCUT_CLAUSE_AUTHORITY_ENABLE",
        "ANTCUT_CREATIVE_DRAFT_ENABLE","ANTCUT_TARGET_ENABLE","ANTCUT_TYPED_SESSION_ENABLE"})qputenv(f,"0");
    qunsetenv("ANTCUT_FINITE_SOURCE_FRESH_ENABLE");
    try{
        QTemporaryDir tmp;require(tmp.isValid(),"isolated source-only fixture root");
        SourceSet src{video(tmp,"amber.mp4","red"),video(tmp,"indigo.mp4","blue"),video(tmp,"spruce.mp4","green"),{}};
        for(auto p:{src.first,src.second,src.third})src.sha.insert(p,fileSha(p));
        const auto remove=QStringLiteral("删除第3个视频"),trim=QStringLiteral("删除第二个视频开头1秒");
        for(const Case &c:QList<Case>{
            {"positive-delete",remove,"remove","","",3},{"positive-trim",trim,"trim","","",2},
            {"prepare-revision",remove,"remove","prepare","revision",3},
            {"prepare-same-rev-target",trim,"trim","prepare","target-data",2},
            {"execute-revision",trim,"trim","execute","revision",2},
            {"execute-same-rev-peer",remove,"remove","execute","peer-data",3}}){
            runCase(tmp.filePath(c.name),src,c);
        }
        return 0;
    }catch(const std::exception&e){std::cerr<<"legacy_local_exact_race_actual: "<<e.what()<<"\n";return 1;}
}
