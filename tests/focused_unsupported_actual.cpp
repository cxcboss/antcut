// Independent actual native gate. Original legacy_structure_flow assertions
// remain unchanged; no remote provider or precomputed success evidence.
#define main original_focused_chat_routing_main
#include "chat_routing.cpp"
#undef main
#include "legacyscoped.h"
#include "turnexecutioncontract.h"
#include <QCryptographicHash>
#include <iostream>

namespace {
QByteArray sourceHash(const QString&path){
    QFile f(path);require(f.open(QIODevice::ReadOnly),"synthetic source");
    QCryptographicHash h(QCryptographicHash::Sha256);require(h.addData(&f),"source hash");return h.result();
}
QJsonObject jobFor(Store&db,const QString&pid,const QString&prompt){
    for(auto v:db.list("jobs")){const auto j=v.toObject();if(j["scope"]==pid&&j["prompt"]==prompt)return j;}
    return {};
}
bool terminal(const QJsonObject&j){return QStringList{"completed","failed","awaiting_input","cancelled","paused"}.contains(j["status"].toString());}
void noWrite(Store&db,const QString&pid,const QJsonObject&before,const QJsonObject&j){
    const auto jid=j["id"].toString();
    require(!jid.isEmpty()&&db.get("documents",pid)==before&&!db.hasRoundEdits(pid,jid)&&
        j["commands"].toArray().isEmpty()&&j["scopeBoundSteps"].toArray().isEmpty()&&
        !j["savedTimelineEdit"].toBool()&&!j["outcomePartial"].toBool()&&j["outputPath"].toString().isEmpty(),
        "zero native write, receipt, partial outcome or artifact");
}
void answer(Endpoint&ep,QString message,QJsonArray commands={}){
    ep.answer(3,0,QString::fromUtf8(QJsonDocument(QJsonObject{{"reply",message},{"commands",commands}}).toJson(QJsonDocument::Compact)));
}
}
int main(int argc,char**argv){
    QGuiApplication app(argc,argv);app.setQuitOnLastWindowClosed(false);
    for(auto flag:{"ANTCUT_TYPED_INTENT_ENABLE","ANTCUT_STRUCTURED_INTENT_ENABLE","ANTCUT_CREATIVE_DRAFT_ENABLE",
        "ANTCUT_OWNER_ROUTE_ENABLE","ANTCUT_CLAUSE_AUTHORITY_ENABLE","ANTCUT_TARGET_ENABLE","ANTCUT_READ_EVIDENCE_SELECTION_ENABLE"})
        qputenv(flag,"0");
    try{
        QTemporaryDir area;require(area.isValid(),"isolated fixture");
        QStringList paths;QList<QByteArray> hashes;QVariantList urls;
#ifdef Q_OS_WIN
        const auto encoder="libopenh264";
#else
        const auto encoder="libx264";
#endif
        for(const auto&color:QStringList{"cyan","magenta"}){
            const auto path=area.filePath(color+".mp4");
            require(QProcess::execute("ffmpeg",{"-nostdin","-v","error","-f","lavfi","-i",
                QString("color=%1:s=160x90:r=25:d=3").arg(color),"-c:v",encoder,"-pix_fmt","yuv420p",
                "-threads","1",path})==0,"synthetic source generation");
            paths.append(path);hashes.append(sourceHash(path));urls.append(QUrl::fromLocalFile(path));
        }
        const auto root=area.filePath("db");MediaEngine media;Studio studio(root,&media);Store db(root);Endpoint ep;
        studio.newProject("focused unsupported synthetic fixture");studio.importUrls(urls);
        awaitCondition(studio,[&]{return studio.timelineClips().size()==2&&!studio.busy();});
        const auto pid=studio.projectId();auto before=db.get("documents",pid);
        const auto second=before["clips"].toArray().at(1).toObject()["id"].toString();

        // Actual how-to using the built-in local editor, before configuring
        // any provider. It stays advice even with a precise existing target.
        const QString howTo="怎么把第二个视频开头剪去半秒？先告诉我做法";
        require(TurnExecutionContract::inspect(howTo).kind==TurnExecutionContract::Kind::Read,"how-to owner read act");
        require(studio.send(howTo),studio.error());
        awaitCondition(studio,[&]{return terminal(jobFor(db,pid,howTo));});
        auto j=jobFor(db,pid,howTo);
        require(j["status"]=="completed"&&j["reply"].toString().contains("修剪")&&ep.models.isEmpty(),"genuine local how-to");
        noWrite(db,pid,before,j);

        require(studio.saveConnection({{"id","focused-fixture"},{"name","isolated loopback"},{"kind","api"},{"model","model-alpha"},
            {"endpoint",ep.url()},{"vision",false},{"visionAuto",false}}),studio.error());
        studio.setActiveConnectionId("focused-fixture");
        auto start=[&](const QString&prompt){
            require(!ep.pending,"unexpected pre-existing endpoint request");
            const auto posts=ep.models.size();require(studio.send(prompt),studio.error());
            awaitCondition(studio,[&]{return ep.pending||terminal(jobFor(db,pid,prompt));});
            require(ep.pending&&ep.lastPlan.value("prompt")==prompt&&ep.models.size()==posts+1,
                "one actual owner-scoped planner request");
            return posts;
        };
        auto finish=[&](const QString&prompt,int posts){
            awaitCondition(studio,[&]{return ep.pending||terminal(jobFor(db,pid,prompt));});
            require(!ep.pending&&ep.models.size()==posts+1,"unexpected extra planner/retry after honest terminal");
            return jobFor(db,pid,prompt);
        };
        const QString unsupported="把第二段视频做成三重曝光";
        require(TurnExecutionContract::inspect(unsupported).kind==TurnExecutionContract::Kind::Edit&&
            EditOutcome::expected(unsupported,true).isEmpty(),"fixture must prove present edit without recognized executable effect");
        const auto req=ScopeEvidence::inspect(unsupported,true);
        require(req.scoped&&req.mentions.size()==1&&ScopeEvidence::resolve(before,req.mentions.first())==second&&
            LegacyScoped::compile(before,unsupported).isEmpty(),"independently unique existing clip and no exact command");
        auto posts=start(unsupported);
        j=jobFor(db,pid,unsupported);const auto binding=j["scopeAtSend"].toObject();
        require(ScopeEvidence::matches(binding,pid,j["messageId"].toString(),unsupported,before)&&
            !binding["exactLegacyPlan"].isObject()&&!binding["exactLegacyRequired"].toBool(),"actual send-time scope witness");
        answer(ep,"请明确操作参数。");
        j=finish(unsupported,posts);
        const auto reason=QStringLiteral("未找到可执行的指定片段操作，草稿未修改。");
        require(j["status"]=="failed"&&j["phase"]=="未执行"&&j["error"]==reason&&j["reply"]==reason&&
            j["outcomeNotVerified"].toBool()&&!j["outcomeVerified"].toBool()&&
            !j["needsInputQuestion"].isString()&&!db.applied("dialogue-terminal/"+j["id"].toString()),
            "unsupported focused owner request has bounded honest non-clarification failure");
        noWrite(db,pid,before,j);
        // A genuinely concrete input request is not mistaken for unsupported.
        const QString reference="把第一段视频做成多重曝光",ask="请提供效果参考样片。";
        posts=start(reference);answer(ep,ask);
        j=finish(reference,posts);
        require(j["status"]=="awaiting_input"&&j["reply"]==ask&&j["needsInputQuestion"]==ask&&
            db.applied("dialogue-terminal/"+j["id"].toString()),"genuine specific clarification kept");
        noWrite(db,pid,before,j);

        // Actual supported exact operation: require the native step and
        // atomic before/after receipt, non-target row identity and undo.
        const QString exact="只对第二段视频保留前1秒，其他内容保持原样";
        const QJsonObject exactCommand{{"type","trim"},{"clipId",second},{"inMs",0},{"durationMs",1000}};
        posts=start(exact);
        require(jobFor(db,pid,exact)["scopeAtSend"].toObject()["exactLegacyPlan"].isObject(),
            "supported control independently compiled at send");
        answer(ep,"候选修剪。",QJsonArray{QJsonObject{{"type","trim"},{"clipId","C2"},{"inMs",0},{"durationMs",1000}}});
        j=finish(exact,posts);
        const auto after=db.get("documents",pid);const auto steps=j["scopeBoundSteps"].toArray();
        require(j["status"]=="completed"&&steps.size()==1&&db.hasRoundEdits(pid,j["id"].toString())&&
            after["clips"].toArray().at(0)==before["clips"].toArray().at(0)&&
            ScopeEvidence::referenceRow(after,second)["durationMs"]==1000,"actual exact scoped edit");
        const auto step=steps.first().toObject();const auto sid=step["stepId"].toString(),jid=j["id"].toString();
        const auto receipt=db.get("scopedWriteReceipts",jid+"/"+sid);
        require(step["command"]==exactCommand&&receipt["beforeHash"]==ScopeEvidence::snapshotHash(before)&&
            receipt["afterHash"]==ScopeEvidence::snapshotHash(after)&&
            receipt["exactResultHash"]==LegacyScoped::resultHash(before,after,exactCommand)&&
            db.applied("delta/"+pid+"/"+jid+"/"+sid),"native exact receipt");
        studio.undo();require(db.get("documents",pid)["clips"]==before["clips"],"real undo");
        before=db.get("documents",pid);

        const QString broad="帮我调整一下视频",dual="你想调整哪一个片段？具体希望怎样修改？";
        posts=start(broad);answer(ep,dual);j=finish(broad,posts);
        require(j["status"]=="awaiting_input"&&j["needsInputQuestion"]==dual&&j["reply"]==dual&&
            db.applied("dialogue-terminal/"+j["id"].toString()),"broad genuine dual clarification preserved");
        noWrite(db,pid,before,j);
        for(qsizetype i=0;i<paths.size();++i)require(sourceHash(paths.at(i))==hashes.at(i),"original source bytes changed");
        std::cerr<<"FOCUSED_UNSUPPORTED_ACTUAL bounded terminal / how-to / concrete clarification / exact receipt undo / dual PASS\n";
        return 0;
    }catch(const std::exception&e){std::cerr<<"focused unsupported actual: "<<e.what()<<"\n";return 1;}
}
