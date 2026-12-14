// Local synthetic documents and a loopback candidate provider. Real native
// send/prepare/typed application, not a feature classifier imitation.
#define main prior_chat_flow_entry
#include "chat_routing.cpp"
#undef main
#include "ownerroute.h"
#include "typedintent.h"
#include "creativeauthority.h"
#include "scopeevidence.h"
#include <iostream>
namespace {
void until(const std::function<bool()>&ready,int ms=25000,std::source_location at=std::source_location::current()){
    QElapsedTimer t;t.start();while(!ready()){require(t.elapsed()<ms,QString("timeout:%1").arg(at.line()));QCoreApplication::processEvents(QEventLoop::AllEvents,20);QThread::msleep(5);}
}
bool terminalRoute(const QJsonObject&j){return QStringList{"completed","failed","awaiting_input","cancelled","paused"}.contains(j["status"].toString());}
}
int main(int argc,char**argv){
    QGuiApplication app(argc,argv);app.setQuitOnLastWindowClosed(false);
    try{
        require(TypedIntent::ownerRouteEnabled()&&TypedIntent::structuredEnabled(),"turn on isolated owner route");
        QTemporaryDir temp;require(temp.isValid(),"temp");
        const auto folder=temp.filePath("media");QDir().mkpath(folder);QStringList files;
#ifdef Q_OS_WIN
        const QString encoder="libopenh264";
#else
        const QString encoder="libx264";
#endif
        for(int i=0;i<2;++i){
            auto f=QDir(folder).filePath(QString("scene-%1.mov").arg(i));
            require(QProcess::execute("ffmpeg",{"-nostdin","-v","error","-f","lavfi","-i",QString("color=c=%1:s=160x90:r=25:d=4").arg(i?"navy":"white"),
                "-f","lavfi","-i","sine=frequency=399:sample_rate=48000:duration=4","-c:v",encoder,"-threads","1","-pix_fmt","yuv420p","-c:a","pcm_s16le","-t","4",f})==0,"fixture");files.append(f);
        }
        MediaEngine media;Studio studio(temp.filePath("db"),&media);Store db(temp.filePath("db"));Endpoint ep;
        studio.newProject("Synthetic route fixture");
        require(studio.saveConnection({{"id","route-loop"},{"name","local-contract-only"},{"kind","api"},{"model","model-alpha"},{"vision",false},{"endpoint",ep.url()}}),studio.error());
        QVariantList urls;for(const auto&f:files)urls<<QUrl::fromLocalFile(f);studio.importUrls(urls);
        until([&]{return studio.timelineClips().size()==2;});
        studio.perform("subtitle",{{"text","初始合成字幕"},{"startMs",800},{"durationMs",1300}});
        auto seed=db.get("documents",studio.project()["id"].toString());
        seed["width"]=160;seed["height"]=90;seed["fps"]=25;seed["fpsAutomatic"]=false;seed["formatManual"]=true;
        QJsonArray normalized;int videoIndex=0;
        for(auto v:seed["clips"].toArray()){
            auto clip=v.toObject();
            if(clip["track"]=="video"){clip["startMs"]=videoIndex++*4000;clip["durationMs"]=4000;clip["inMs"]=0;}
            if(clip["track"]=="subtitle"&&!clip["inMs"].isDouble())clip["inMs"]=0;
            normalized.append(clip);
        }
        seed["clips"]=normalized;
        require(videoIndex==2,"two synthetic source positions");
        std::cerr<<"fixture normalized "<<ScopeEvidence::snapshotHash(seed).toStdString()<<"\n";
        const auto get=[&](const QString&pid){return db.get("documents",pid);};
        auto fresh=[&](const QString&p){
            auto doc=seed;doc["id"]=newId();doc["revision"]=0;db.saveDocument(doc);const auto pid=doc["id"].toString();
            studio.openProject(pid);studio.setActiveConnectionId("route-loop");
            require(studio.send(p),studio.error());QString id;
            until([&]{for(auto v:db.list("jobs")){const auto j=v.toObject();if(j["scope"]==pid&&j["prompt"]==p){id=j["id"].toString();break;}}return !id.isEmpty();});
            until([&]{return ep.pending||terminalRoute(db.get("jobs",id));});return QPair{doc,id};
        };
        auto reply=[&](QJsonObject candidate,QString msg,QJsonArray evidence={}){
            ep.answer(4,0,QString::fromUtf8(QJsonDocument(QJsonObject{{"reply",msg},{"commands",QJsonArray{}},{"intentSpec",candidate},{"intentEvidence",evidence}}).toJson(QJsonDocument::Compact)));
        };
        auto cand=[&](const QJsonObject&job,QString kind){
            const auto c=ep.lastPlan["typedIntentContract"].toObject();require(!c["binding"].toObject().isEmpty(),"missing host binding");
            return QJsonObject{{"schema_version",1},{"binding",c["binding"]},{"kind",kind},{"objective",job["prompt"]},
                {"target_ids",QJsonArray{}},{"commands",QJsonArray{}},{"postconditions",QJsonArray{}},{"export_ticket_id",QJsonValue::Null},
                {"clarification",QJsonValue::Null}};
        };
        auto pick=[&](const QJsonObject&doc,QString track,int idx=0){
            QList<QJsonObject> rows;for(auto v:doc["clips"].toArray())if(v.toObject()["track"]==track)rows.append(v.toObject());
            std::sort(rows.begin(),rows.end(),[](auto a,auto b){return a["startMs"].toInteger()<b["startMs"].toInteger();});
            require(rows.size()>idx,"missing row");return rows[idx];
        };
        auto settle=[&](const QString&id){until([&]{return terminalRoute(db.get("jobs",id));});return db.get("jobs",id);};
        int passed=0;
        for(const QString &p:QStringList{"以后我自己再静音第二段，现在只看看总时长","如果我之后决定重剪，先告诉我现在的分辨率","怎么给第三段静音，别改草稿"}){
            auto [base,id]=fresh(p);const auto j=db.get("jobs",id);
            require(ep.pending&&ep.lastPlan["typedIntentContract"].toObject()["ownerRouteMode"]=="query_only"&&
                ep.lastPlan["typedIntentContract"].toObject()["operations"].toArray().isEmpty()&&j["analysis"].toArray().isEmpty(),"query wrongly blocked or opened source");
            // The deterministic loopback responds from the actual projected
            // metadata, not from a hidden expected answer oracle.
            const auto metadata=ep.lastPlan["project"].toObject();
            QString answer;
            if(p.contains("总时长")){
                qint64 measured=0;
                for(auto v:metadata["clips"].toArray()){const auto c=v.toObject();
                    if(c["disabled"].toBool())continue;
                    measured=qMax(measured,c["startMs"].toInteger()+c["durationMs"].toInteger());}
                require(measured==8000,"current duration projection missing");
                answer=QString("当前总时长 %1 毫秒。").arg(measured);
            }else if(p.contains("分辨率")){
                require(metadata["width"]==base["width"]&&metadata["height"]==base["height"],"current dimensions projection missing");
                answer=QString("当前分辨率 %1 × %2。").arg(metadata["width"].toInt()).arg(metadata["height"].toInt());
            }else answer="选中要处理的视频，在片段音量中设为零。";
            reply(cand(j,"query"),answer);const auto done=settle(id);
            require(done["status"]=="completed"&&done["reply"].toString().contains(answer)&&ScopeEvidence::snapshotHash(get(base["id"].toString()))==ScopeEvidence::snapshotHash(base)&&done["analysis"].toArray().isEmpty(),"metadata read wrote/decoded");++passed;
        }
        // Explicit observation bypasses the finite writer, with only the
        // selected source's validated visual records and no speech decode.
        {
            const QString p="看一下第一段画面是什么场景，别改草稿";
            auto [base,id]=fresh(p);const auto j=db.get("jobs",id);
            const auto projection=ep.lastPlan["readEvidence"].toObject();
            require(ep.pending&&ep.lastPlan["creativeStudyOnly"].toBool()&&!projection.isEmpty()&&
                 j["analysis"].toArray().size()==1&&!j["readEvidenceScope"].toObject()["modes"].toObject()["speech"].toBool(),
                 "actual source read became finite edit or expanded scope");
            QJsonObject choice;
            for(auto v:projection["observations"].toArray()){
                const auto r=v.toObject();if(r["modality"]!="visual_scene")continue;
                for(auto key:{"id","modality","startMs","endMs","literal"})choice[key]=r[key];break;
            }
            require(!choice.isEmpty(),"no genuine visual observation");
            ep.answer(4,0,QString::fromUtf8(QJsonDocument(QJsonObject{{"reply","model words not authority"},{"commands",QJsonArray{}},
                {"readOnlyDisposition","answer"},{"readEvidenceSelections",QJsonArray{choice}}}).toJson(QJsonDocument::Compact)));
            const auto done=settle(id);
            require((done["status"]=="completed"||done["status"]=="awaiting_input")&&
                 ScopeEvidence::snapshotHash(get(base["id"].toString()))==ScopeEvidence::snapshotHash(base)&&done["readEvidenceHostAnswer"].toBool(),
                 "actual scoped observation not published read-only");++passed;
        }
        // Legitimate exact finite operation protects the other row plus no new layers.
        {
            const QString p="第一段视频静音，第二段视频不动，不生成新字幕";
            auto [base,id]=fresh(p);const auto target=pick(base,"video"),other=pick(base,"video",1),job=db.get("jobs",id);
            if(ep.pending){
                const auto bound=db.get("typedIntentBases",job["messageId"].toString());
                std::cerr<<"finite basis "<<bound["state"].toString().toStdString()<<" "<<bound["ownerRouteMode"].toString().toStdString()<<" reason="<<bound["reason"].toString().toStdString()<<"\n"; 
                auto c=cand(job,"edit");auto changed=target;changed["volume"]=0.;
                c["target_ids"]=QJsonArray{target["id"]};c["commands"]=QJsonArray{QJsonObject{{"op","volume"},{"clip_id",target["id"]},{"gain",0.}}};
                c["postconditions"]=QJsonArray{QJsonObject{{"kind","clip_fields"},{"clip_id",target["id"]},{"fields",QJsonObject{{"volume",0.}}}}};
                reply(c,"保留第二段原样",QJsonArray{QJsonObject{{"clip_id",target["id"]},{"op","volume"},{"user_text","第一段视频静音"}}});
            }
            const auto done=settle(id),actual=get(base["id"].toString());std::cerr<<"finite "<<done["status"].toString().toStdString()<<" "<<done["error"].toString().toStdString()<<"\n";
            require(done["status"]=="completed"&&pick(actual,"video")["volume"].toDouble(1)==0.&&pick(actual,"video",1)==other&&
                pick(actual,"subtitle")==pick(base,"subtitle"),"authorized finite scope wrong");++passed;
        }
        // Two protected/unknown mixed clauses cannot become generic source study.
        for(const QString &p:QStringList{"剪成一条短片，删除第二条现有字幕","第一段视频静音，第三段视频不动","第一段视频静音，原声细节都优化","先别修改草稿，把第一段视频剪短1秒"}){
            auto [base,id]=fresh(p);const auto j=db.get("jobs",id);
            require(ep.pending&&ep.lastPlan["typedIntentContract"].toObject()["ownerRouteMode"]=="clarify_only"&&j["analysis"].toArray().isEmpty(),"unknown/unsupported must clarify without source");
            auto c=cand(j,"clarify");c["clarification"]="请明确本次目标。";reply(c,"请明确本次目标。");
            const auto done=settle(id);require(done["status"]=="awaiting_input"&&ScopeEvidence::snapshotHash(get(base["id"].toString()))==ScopeEvidence::snapshotHash(base),"unsupported mixed request mutated");++passed;
        }
        // A malicious valid-looking candidate under actual read-only request is rejected.
        {
            const QString p="如果以后需要把第一段视频静音，先告诉我当前时长";
            auto [base,id]=fresh(p);const auto j=db.get("jobs",id),target=pick(base,"video");
            require(ep.pending&&ep.lastPlan["typedIntentContract"].toObject()["ownerRouteMode"]=="query_only","read route missing");
            auto c=cand(j,"edit");c["target_ids"]=QJsonArray{target["id"]};c["commands"]=QJsonArray{QJsonObject{{"op","volume"},{"clip_id",target["id"]},{"gain",0.}}};
            c["postconditions"]=QJsonArray{QJsonObject{{"kind","clip_fields"},{"clip_id",target["id"]},{"fields",QJsonObject{{"volume",0.}}}}};
            reply(c,"模拟恶意误解",QJsonArray{QJsonObject{{"clip_id",target["id"]},{"op","volume"},{"user_text","把第一段视频静音"}}});
            const auto done=settle(id);require(done["status"]!="completed"&&ScopeEvidence::snapshotHash(get(base["id"].toString()))==ScopeEvidence::snapshotHash(base),"query-only candidate promoted");++passed;
        }
        for(bool valid:{false,true}){
            const QString p="第一条字幕改为：晨间合成记录";
            auto [base,id]=fresh(p);const auto j=db.get("jobs",id),target=pick(base,valid?"subtitle":"video");
            require(ep.pending&&ep.lastPlan["typedIntentContract"].toObject()["ownerRouteMode"]=="semantic_only","exact literal semantic normalization not reached");
            auto c=cand(j,"edit");c["target_ids"]=QJsonArray{target["id"]};c["commands"]=QJsonArray{QJsonObject{{"op","caption_text"},{"clip_id",target["id"]},{"text","晨间合成记录"}}};
            c["postconditions"]=QJsonArray{QJsonObject{{"kind","clip_fields"},{"clip_id",target["id"]},{"fields",QJsonObject{{"text","晨间合成记录"},{"startMs",target["startMs"]},{"durationMs",target["durationMs"]}}}}};
            reply(c,"按用户提供文字",QJsonArray{QJsonObject{{"clip_id",target["id"]},{"op","caption_text"},{"user_text",p}}});
            const auto done=settle(id);std::cerr<<"semantic valid="<<valid<<" "<<done["status"].toString().toStdString()<<" "<<done["error"].toString().toStdString()<<"\n";
            if(valid)require(done["status"]=="completed"&&pick(get(base["id"].toString()),"subtitle")["text"]=="晨间合成记录","lossless semantic rebound not applied");
            else require(done["status"]!="completed"&&ScopeEvidence::snapshotHash(get(base["id"].toString()))==ScopeEvidence::snapshotHash(base),"semantic candidate promoted wrong role");
            ++passed;
        }
        std::cout<<"PASS "<<passed<<" native route/authorization controls. Whole creative actual tested separately.\n";return 0;
    }catch(const std::exception&e){std::cerr<<e.what()<<"\n";return 1;}
}
