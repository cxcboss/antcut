// Actual native loopback first-empty bounded scoped repair. The original
// requestintent fixture/order/assertions are retained separately.
#define main original_chat_routing_main
#include "chat_routing.cpp"
#undef main
#include "core/store.h"
#include "scopeevidence.h"
#include "legacyscoped.h"
#include <iostream>

namespace {
QJsonObject jobFor(Store &db,const QString &pid,const QString &prompt){
    for(auto v:db.list("jobs")){
        const auto j=v.toObject();if(j.value("projectId")==pid&&j.value("prompt")==prompt)return j;
    }
    return {};
}
bool terminal(const QJsonObject &j){
    return QStringList{"completed","failed","awaiting_input","cancelled","paused"}.contains(j.value("status").toString());
}
}
int main(int argc,char **argv){
    QGuiApplication app(argc,argv);app.setQuitOnLastWindowClosed(false);
    qputenv("ANTCUT_TYPED_INTENT_ENABLE","0");
    qputenv("ANTCUT_STRUCTURED_INTENT_ENABLE","0");
    qputenv("ANTCUT_CREATIVE_DRAFT_ENABLE","0");
    try{
        QTemporaryDir mediaRoot;require(mediaRoot.isValid(),"isolated media");
#ifdef Q_OS_WIN
        constexpr auto encoder="libopenh264";
#else
        constexpr auto encoder="libx264";
#endif
        const auto source=mediaRoot.filePath("source.mp4");
        require(QProcess::execute("ffmpeg",{"-nostdin","-v","error","-f","lavfi","-i","color=blue:s=160x90:r=25:d=2",
            "-c:v",encoder,"-pix_fmt","yuv420p",source})==0,"actual synthetic source");
        QVariantList urls;QMap<QString,QByteArray> hashes;
        auto hash=[](const QString &path){
            QFile f(path);require(f.open(QIODevice::ReadOnly),"source hash");
            QCryptographicHash h(QCryptographicHash::Sha256);require(h.addData(&f),"source hash read");return h.result();
        };
        for(int i=0;i<4;++i){
            auto p=mediaRoot.filePath(QString("shot-%1.mp4").arg(i));require(QFile::copy(source,p),"fixture copy");
            urls.append(QUrl::fromLocalFile(p));hashes[p]=hash(p);
        }
        const QString prompt=QStringLiteral("把第2个镜头缩短到一秒，其他轨不要动");
        for(const auto &mode:QStringList{"positive","wrong-target","extra-command","stale","cancel","persisted-null","malformed-object"}){
            QTemporaryDir sandbox;require(sandbox.isValid(),"isolated store");
            MediaEngine media;Studio s(sandbox.path(),&media);Store db(sandbox.path());Endpoint ep;
            s.newProject("scope repair fixture");
            require(s.saveConnection({{"id","synthetic"},{"name","synthetic loopback"},{"model","fixture-local"},
                {"endpoint",ep.url()},{"kind","api"},{"vision",false},{"visionAuto",false}}),s.error());
            s.setActiveConnectionId("synthetic");
            s.importUrls(urls);
            awaitCondition(s,[&]{return s.timelineClips().size()==4&&!s.busy();});
            const auto pid=s.project()["id"].toString();
            const auto before=db.get("documents",pid);
            const auto rows=before.value("clips").toArray();
            s.setSelectedClipId(rows.first().toObject().value("id").toString());
            const auto wanted=rows.at(1).toObject().value("id").toString();
            const auto allowances=ScopeEvidence::legacyAllowances(before,prompt);
            require(!LegacyScoped::requiresExact(prompt)&&allowances.size()==1&&allowances.first().clipId==wanted&&
                allowances.first().type=="trim"&&allowances.first().duration==1000,"independent bounded owner allowance");
            require(s.send(prompt),s.error());
            int auxiliary=0,plans=0;
            auto waitPlan=[&]{
                awaitCondition(s,[&]{return ep.pending||terminal(jobFor(db,pid,prompt));});
                while(ep.pending&&!ep.lastPlan.value("prompt").isString()&&ep.imageCount>0){
                    require(++auxiliary<=4,"unexpected auxiliary loop");
                    QJsonArray descriptions,segments;
                    for(int i=0;i<ep.imageCount;++i){descriptions.append("蓝色场记板");segments.append(QJsonObject{{"description","蓝色场记板"},{"ocr",QJsonArray{}}});}
                    ep.answer(3,0,QString::fromUtf8(QJsonDocument(QJsonObject{{"descriptions",descriptions},{"segments",segments}}).toJson(QJsonDocument::Compact)));
                    awaitCondition(s,[&]{return ep.pending||terminal(jobFor(db,pid,prompt));});
                }
                require(ep.pending&&ep.lastPlan.value("prompt")==prompt,"actual bound owner plan missing");
                ++plans;
            };
            waitPlan();
            const auto first=jobFor(db,pid,prompt);
            require(ScopeEvidence::matches(first.value("scopeAtSend").toObject(),pid,first.value("messageId").toString(),prompt,before)&&
                !first.contains("localProjectAtSend")&&!first.contains("localProjectCommand"),"valid initial binding and absent management authority");
            const auto jid=first.value("id").toString();require(!jid.isEmpty(),"actual job");
            ep.answer(3,0,R"({"reply":"本地回放回复","commands":[]})");
            waitPlan();
            auto second=jobFor(db,pid,prompt);
            require(plans==2&&second.value("planValidationAttempts")==1&&!second.value("planFeedback").toString().isEmpty()&&
                !ep.lastPlan.value("planFeedback").toString().isEmpty()&&
                second.value("scopeAtSend")==first.value("scopeAtSend")&&db.get("documents",pid)==before&&
                !second.contains("localProjectAtSend")&&!second.contains("localProjectCommand"),
                "retry materialized false project authority or changed source binding/snapshot");
            auto expected=before;
            if(mode=="stale"){
                auto changedRows=expected.value("clips").toArray();
                auto peer=changedRows.at(3).toObject();peer["volume"]=.67;changedRows.replace(3,peer);
                expected["clips"]=changedRows;db.saveDocument(expected);
            }else if(mode=="persisted-null"||mode=="malformed-object"){
                // Simulate persisted legacy damaged metadata from an earlier
                // runtime, not actual current owner authorization.
                second["localProjectAtSend"]=mode=="persisted-null"?QJsonValue(QJsonValue::Null):QJsonValue(QJsonObject{{"version",0}});
                second["localProjectCommand"]=QJsonValue::Null;
                db.put("jobs",jid,second);db.put("jobHeads",jid,second);
            }
            if(mode=="cancel"){
                s.cancelJob(jid);
            }else{
                QJsonArray commands{QJsonObject{{"type","trim"},{"clipId",mode=="wrong-target"?"C1":"C2"},{"inMs",200},{"durationMs",1000}}};
                if(mode=="extra-command")commands.append(QJsonObject{{"type","remove"},{"clipId","C3"}});
                ep.answer(3,0,QString::fromUtf8(QJsonDocument(QJsonObject{{"reply","候选"},{"commands",commands}}).toJson(QJsonDocument::Compact)));
            }
            awaitCondition(s,[&]{return terminal(jobFor(db,pid,prompt));});
            const auto done=jobFor(db,pid,prompt),after=db.get("documents",pid);
            require(ep.models.size()==plans+auxiliary,"unexpected post-repair extra provider call");
            if(mode=="positive"){
                const auto clips=after.value("clips").toArray();
                require(done.value("status")=="completed"&&clips.size()==rows.size()&&after.value("assets")==before.value("assets")&&
                    after.value("revision").toInteger()==before.value("revision").toInteger()+1&&
                    clips.at(0)==rows.at(0)&&clips.at(2)==rows.at(2)&&clips.at(3)==rows.at(3),"positive actual edit and every peer");
                const auto changed=clips.at(1).toObject();
                require(changed.value("id")==wanted&&changed.value("inMs")==200&&changed.value("durationMs")==1000&&
                    changed.value("startMs")==rows.at(1).toObject().value("startMs"),"exact selected source subrange/placement");
                const auto steps=done.value("scopeBoundSteps").toArray();require(steps.size()==1,"native scoped proof missing");
                const auto sid=steps.first().toObject().value("stepId").toString();
                const auto receipt=db.get("scopedWriteReceipts",jid+"/"+sid);
                require(!sid.isEmpty()&&receipt.value("beforeHash")==ScopeEvidence::snapshotHash(before)&&
                    receipt.value("afterHash")==ScopeEvidence::snapshotHash(after)&&
                    db.applied("delta/"+pid+"/"+jid+"/"+sid)&&db.hasRoundEdits(pid,jid),"atomic exact receipt missing");
                require(!done.contains("localProjectAtSend")&&!done.contains("localProjectCommand"),"false project auth persisted");
                s.undo();require(db.get("documents",pid).value("clips")==before.value("clips"),"actual undo");
            }else{
                require(done.value("status")==(mode=="cancel"?"cancelled":"failed")&&after==expected&&
                    !db.hasRoundEdits(pid,jid)&&!done.value("outcomePartial").toBool()&&
                    !done.value("savedTimelineEdit").toBool(),"negative wrote, false complete or lost manual change: "+mode);
                for(auto v:done.value("commands").toArray()){
                    const auto sid=v.toObject().value("stepId").toString();
                    require(sid.isEmpty()||!db.applied("delta/"+pid+"/"+jid+"/"+sid),"negative actual applied marker");
                }
            }
            std::cout<<"SCOPED_REPAIR "<<mode.toStdString()<<" status="<<done.value("status").toString().toStdString()
                <<" plans="<<plans<<" auxiliary="<<auxiliary<<" actual_receipt="<<(mode=="positive")<<std::endl;
        }
        for(auto it=hashes.cbegin();it!=hashes.cend();++it)require(hash(it.key())==it.value(),"source bytes changed");
        return 0;
    }catch(const std::exception&e){std::cerr<<e.what()<<std::endl;return 1;}
}
