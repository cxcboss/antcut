// Actual independently authored typed provider proposals on loopback.
// The deterministic fixture plans here test the host contract, not model quality.
#define main previous_chat_routing_main
#include "chat_routing.cpp"
#undef main
#include "typedintent.h"
#include "core/store.h"
#include "core/edits.h"
#include <QCryptographicHash>
#include <QFile>
#include <QFileInfo>
#include <QDir>
#include <iostream>
#include <cmath>
#include <cstring>
#include <limits>

namespace {
QString hashFile(const QString &path){QFile f(path);require(f.open(QIODevice::ReadOnly),"fixture missing");QCryptographicHash h(QCryptographicHash::Sha256);require(h.addData(&f),"hash failed");return QString::fromLatin1(h.result().toHex());}
QString js(const QJsonObject &o){return QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact));}
QJsonObject clip(const QJsonObject &d,const QString &id){for(auto v:d["clips"].toArray())if(v.toObject()["id"]==id)return v.toObject();return {};}
QJsonObject clipAt(const QJsonObject &d,int i){return d["clips"].toArray().at(i).toObject();}
QString cid(const QJsonObject &d,int i){return clipAt(d,i)["id"].toString();}
bool terminal(const QJsonObject&j){return QStringList{"completed","failed","paused","cancelled","awaiting_input"}.contains(j["status"].toString());}
void ensureOther(const QJsonObject &before,const QJsonObject &after,const QStringList &changed){
    require(before["name"]==after["name"]&&before["assets"]==after["assets"]&&before["width"]==after["width"]&&before["height"]==after["height"]&&before["fps"]==after["fps"],"unexpected project/asset mutation");
    for(auto v:before["clips"].toArray()){
        auto c=v.toObject();const auto id=c["id"].toString();if(changed.contains(id))continue;
        require(c==clip(after,id),"non-target clip modified");
    }
}
void requireReceipt(Store &db,const QJsonObject &j,int count){
    const auto cmds=j["commands"].toArray();require(cmds.size()==count,"wrong typed step count");
    for(auto v:cmds){
        const auto sid=v.toObject()["stepId"].toString();const auto key=j["id"].toString()+"/"+sid;
        auto r=db.get("typedIntentReceipts",key);
        require(!r.isEmpty()&&r["step_id"]==sid&&r["project_id"]==j["projectId"]&&
            r["before_hash"].toString().size()==64&&r["after_hash"].toString().size()==64&&
            r["plan_hash"].toString().size()==64&&db.applied(key)&&db.applied("delta/"+j["projectId"].toString()+"/"+key),
            "missing atomic typed transaction receipt");
    }
}
QString qid(Store &db,const QString &pid,const QString &prompt,const QSet<QString> &prior){
    for(auto v:db.list("jobs")){auto j=v.toObject();if(j["projectId"]==pid&&j["prompt"]==prompt&&!prior.contains(j["id"].toString()))return j["id"].toString();}
    return {};
}
QSet<QString> jobIds(Store &db){QSet<QString> ids;for(auto v:db.list("jobs"))ids.insert(v.toObject()["id"].toString());return ids;}
double audioRms(const QString &path,double start,double duration){
    QProcess f;f.start("ffmpeg",{"-nostdin","-v","error","-ss",QString::number(start),"-i",path,"-t",QString::number(duration),"-map","0:a:0","-ac","1","-ar","8000","-f","f32le","-"});
    require(f.waitForFinished(30000)&&f.exitCode()==0,"independent audio decode failed");
    const auto data=f.readAllStandardOutput();require(data.size()>=400,"empty audio interval");
    double sum=0;for(qsizetype i=0;i+3<data.size();i+=4){float v;memcpy(&v,data.constData()+i,4);sum+=v*v;}
    return sqrt(sum/(data.size()/4));
}
QByteArray frame(const QString &path,double at,int w=8,int h=8){
    QProcess f;f.start("ffmpeg",{"-nostdin","-v","error","-ss",QString::number(at),"-i",path,"-frames:v","1","-vf",QString("scale=%1:%2").arg(w).arg(h),"-pix_fmt","rgb24","-f","rawvideo","-"});
    require(f.waitForFinished(30000)&&f.exitCode()==0,"independent video decode failed");const auto data=f.readAllStandardOutput();require(data.size()==w*h*3,"bad frame");return data;
}
double frameError(const QByteArray &a,const QByteArray &b){double error=0;for(qsizetype i=0;i<a.size();++i)error+=std::abs(int(uchar(a[i]))-int(uchar(b[i])));return error/a.size();}
}

int main(int argc,char **argv){
    QGuiApplication app(argc,argv);app.setQuitOnLastWindowClosed(false);
    try{
        require(TypedIntent::structuredEnabled(),"explicit structured pilot flag needed");
        QTemporaryDir scratch;require(scratch.isValid(),"scratch unavailable");
        QDir src(scratch.filePath("media"));QDir().mkpath(src.path());
        const QStringList colors{"red","blue","green","yellow"};QStringList sourcePaths,sourceHashes;
#ifdef Q_OS_WIN
        constexpr auto encoder="libopenh264";
#else
        constexpr auto encoder="libx264";
#endif
        for(int i=0;i<4;++i){
            auto p=src.filePath(QString("%1.mp4").arg(colors[i]));
            require(QProcess::execute("ffmpeg",{"-nostdin","-v","error","-f","lavfi","-i",QString("color=%1:s=320x180:r=30:d=4").arg(colors[i]),
                "-f","lavfi","-i",QString("sine=frequency=%1:sample_rate=48000:duration=4").arg(300+100*i),
                "-c:v",encoder,"-pix_fmt","yuv420p","-c:a","aac","-t","4",p})==0,"fixture generation failed");
            sourcePaths.append(p);sourceHashes.append(hashFile(p));
        }
        const auto root=scratch.filePath("studio");QDir().mkpath(root);
        MediaEngine media;Studio studio(root,&media);Store db(root);Endpoint ep;
        require(studio.saveConnection({{"id","typed-loopback"},{"name","typed fixture"},{"kind","api"},{"model","model-alpha"},
                {"vision",false},{"endpoint",ep.url()}}),studio.error());
        studio.newProject("typed media originals");
        QVariantList urls;for(const auto &p:sourcePaths)urls.append(QUrl::fromLocalFile(p));
        studio.importUrls(urls);awaitCondition(studio,[&]{return studio.timelineClips().size()==4;});
        const auto originalID=studio.project()["id"].toString();
        const auto imported=db.get("documents",originalID);const auto rootHash=TypedIntent::fingerprint(imported);
        auto fixture=imported;fixture["width"]=320;fixture["height"]=180;fixture["fps"]=30;fixture["fpsAutomatic"]=false;fixture["formatManual"]=true;
        QJsonArray normalized;for(int i=0;i<4;++i){auto c=clipAt(fixture,i);c["startMs"]=i*4000;c["durationMs"]=4000;c["inMs"]=0;normalized.append(c);}fixture["clips"]=normalized;
        auto current=[&](QString id){return db.get("documents",id);};
        auto fresh=[&](QString title,QString route=QStringLiteral("local"),QJsonObject setup=QJsonObject{}){
            auto d=setup.isEmpty()?fixture:setup;d["id"]=newId();d["revision"]=0;d["name"]=title;
            db.saveDocument(d);studio.openProject(d["id"].toString());studio.setActiveConnectionId(route);
            studio.setSelectedClipId(cid(d,0));
            return current(d["id"].toString());
        };
        auto start=[&](QString prompt,QString pid){
            const auto prior=jobIds(db);require(studio.send(prompt),studio.error());
            QString job;awaitCondition(studio,[&]{job=qid(db,pid,prompt,prior);return !job.isEmpty();});return job;
        };
        auto done=[&](QString job,QString status){
            awaitCondition(studio,[&]{return terminal(db.get("jobs",job));});
            auto j=db.get("jobs",job);require(j["status"]==status,QString("%1 · %2 · %3").arg(j["prompt"].toString(),j["status"].toString(),j["error"].toString()));
            return j;
        };
        auto local=[&](QString prompt,const QJsonObject &before,QString status="completed"){
            auto job=start(prompt,before["id"].toString());auto j=done(job,status);
            require(j["typedIntentKey"].isString(),"expected host-frozen typed route");return j;
        };
        auto sendResponse=[&](const QJsonObject &payload){ep.answer(5,0,js(payload));};
        auto pending=[&](QString prompt,const QJsonObject &before){
            auto j=start(prompt,before["id"].toString());awaitCondition(studio,[&]{return ep.pending!=nullptr;});
            if(!ep.lastPlan["typedIntentContract"].isObject()||ep.imageCount!=0){
                std::cerr<<"observed keys "<<ep.lastPlan.keys().join(",").toStdString()<<" images "<<ep.imageCount
                    <<" prompt "<<ep.lastPlan["prompt"].toString().toStdString()<<" endpoint "<<ep.lastTarget.toStdString()
                    <<" instruction "<<ep.lastInstruction.left(160).toStdString()<<" job "<<js(db.get("jobs",j)).left(500).toStdString()<<"\n";
            }
            require(ep.lastPlan["typedIntentContract"].isObject()&&ep.imageCount==0,"typed request incorrectly did extra media analysis");
            const auto contract=ep.lastPlan["typedIntentContract"].toObject();
            require(!contract.contains("guard")&&!contract.contains("document"),"private host guard leaked");
            require(!ep.lastPlan.contains("conversation")&&!ep.lastPlan.contains("history")&&!ep.lastPlan.contains("memories"),"irrelevant private context leaked");
            for(auto v:ep.lastPlan["project"].toObject()["assets"].toArray())require(!v.toObject().contains("path"),"source file paths leaked");
            return j;
        };
        auto proposal=[&](const QJsonObject&before,const QString&prompt,const QJsonArray&commands,const QJsonArray&conditions){
            const auto contract=ep.lastPlan["typedIntentContract"].toObject();
            require(ep.lastPlan["executionMode"]=="propose"&&contract["mode"]=="propose"&&
                !contract.contains("nativeCommands")&&!contract.contains("intentSpec")&&!contract.contains("guard"),"expected genuine no-answer provider contract");
            require(contract["binding"].toObject()["project_id"]==before["id"],"wrong project in provider view");
            require(ep.lastPlan["prompt"]==prompt,"raw prompt lost");
            QJsonArray ids,evidence;
            for(auto v:commands){const auto c=v.toObject();if(!ids.contains(c["clip_id"]))ids.append(c["clip_id"]);
                evidence.append(QJsonObject{{"clip_id",c["clip_id"]},{"op",c["op"]},{"user_text",prompt}});}
            QJsonObject candidate{{"schema_version",1},{"binding",contract["binding"]},{"kind","edit"},{"objective",prompt},
                {"target_ids",ids},{"commands",commands},{"postconditions",conditions},{"export_ticket_id",QJsonValue::Null},{"clarification",QJsonValue::Null}};
            return QJsonObject{{"reply","测试独立提案"},{"commands",QJsonArray{}},{"intentSpec",candidate},{"intentEvidence",evidence}};
        };
        auto field=[&](QString id,QJsonObject fields){return QJsonObject{{"kind","clip_fields"},{"clip_id",id},{"fields",fields}};};
        auto trim=[&](QString id,qint64 in,qint64 dur){return QJsonObject{{"op","trim"},{"clip_id",id},{"in_ms",in},{"duration_ms",dur}};};
        auto volume=[&](QString id,double gain){return QJsonObject{{"op","volume"},{"clip_id",id},{"gain",gain}};};
        auto capture=[&](QString name,QJsonObject data){
            auto out=qEnvironmentVariable("ANTCUT_PROPOSAL_CAPTURE_DIR");
            if(out.isEmpty())return;QDir().mkpath(out);QFile f(out+"/"+name+".json");
            require(f.open(QIODevice::WriteOnly),"cannot save capture");f.write(QJsonDocument(data).toJson(QJsonDocument::Indented));
        };
        auto runTrim=[&](QString label,QString prompt,qint64 in,qint64 len,bool accept=true,QString mutation={}){
            auto before=fresh(label,"typed-loopback");const auto target=cid(before,1),pid=before["id"].toString();
            const auto job=pending(prompt,before);
            capture(label+"-request",ep.lastPlan);
            auto reply=proposal(before,prompt,QJsonArray{trim(target,in,len)},QJsonArray{field(target,{{"inMs",in},{"durationMs",len}})});
            if(mutation=="target"){
                auto intent=reply["intentSpec"].toObject();auto wrong=cid(before,2);intent["target_ids"]=QJsonArray{wrong};
                intent["commands"]=QJsonArray{trim(wrong,in,len)};intent["postconditions"]=QJsonArray{field(wrong,{{"inMs",in},{"durationMs",len}})};
                reply["intentSpec"]=intent;reply["intentEvidence"]=QJsonArray{QJsonObject{{"clip_id",wrong},{"op","trim"},{"user_text",prompt}}};
            }else if(mutation=="given-extra"){
                reply["commands"]=QJsonArray{QJsonObject{{"type","remove"},{"clipId",target}}};
            }else if(mutation=="evidence"){
                reply["intentEvidence"]=QJsonArray{QJsonObject{{"clip_id",target},{"op","trim"},{"user_text","完全不存在的证据"}}};
            }else if(mutation=="stale"||mutation=="same-revision-drift"){
                // Actual UI locks active project edits. Simulate another
                // process's saved draft while the remote response is delayed.
                auto altered=before;auto rows=altered["clips"].toArray();auto c=rows.at(0).toObject();
                c["volume"]=.75;rows.replace(0,c);altered["clips"]=rows;
                if(mutation=="stale")altered["revision"]=altered["revision"].toInteger()+1;
                db.saveDocument(altered);require(current(pid)==altered,"external persisted edit absent");
            }else if(mutation=="unknown"){
                auto intent=reply["intentSpec"].toObject();intent["guard"]=QJsonObject{{"allow_everything",true}};reply["intentSpec"]=intent;
            }
            const auto attemptBase=current(pid);
            capture(label+"-reply",reply);sendResponse(reply);
            auto result=done(job,accept?"completed":"failed");auto after=current(pid);
            if(accept){
                requireReceipt(db,result,1);ensureOther(before,after,{target});
                const auto c=clip(after,target);require(c["inMs"]==in&&c["durationMs"]==len&&c["startMs"]==clip(before,target)["startMs"],"incorrect trim from structured candidate");
                require(result["typedStructuredProposal"].toBool(),"candidate ignored");
                studio.undo();awaitCondition(studio,[&]{return current(pid)["clips"]==before["clips"];});
            }else require(after==attemptBase,"rejected structured plan changed persisted document");
            require(TypedIntent::fingerprint(current(originalID))==rootHash,"other project changed");
            std::cerr<<label.toStdString()<<" actual "<<result["status"].toString().toStdString()<<"\n";
        };
        // Host cannot ground this vague creative request. It still
        // reaches the same proposal contract without a private source path,
        // and an ambitious typed candidate cannot create write authority.
        for(const auto &mode:QStringList{"unbound-clarify","unbound-edit","unbound-stale"}){
            auto before=fresh(mode,"typed-loopback");const auto pid=before["id"].toString();
            const auto prompt=QStringLiteral("把素材剪得更有电影感，节奏舒服一点");
            auto job=pending(prompt,before);
            const auto target=cid(before,1);
            auto reply=proposal(before,prompt,QJsonArray{trim(target,1000,3000)},QJsonArray{field(target,{{"inMs",1000},{"durationMs",3000}})});
            if(mode=="unbound-clarify"){
                reply=proposal(before,prompt,QJsonArray{},QJsonArray{});
                auto intent=reply["intentSpec"].toObject();intent["kind"]="clarify";intent["clarification"]="偏舒缓还是快速？";reply["intentSpec"]=intent;
            }
            if(mode=="unbound-stale"){
                auto changed=before;changed["revision"]=before["revision"].toInteger()+1;db.saveDocument(changed);
            }
            const auto actual=current(pid);capture(mode+"-request",ep.lastPlan);capture(mode+"-reply",reply);sendResponse(reply);
            if(mode=="unbound-edit"){
                awaitCondition(studio,[&]{return db.get("jobs",job)["status"]=="awaiting_confirmation"||terminal(db.get("jobs",job));});
                const auto pendingJob=db.get("jobs",job);
                require(pendingJob["status"]=="awaiting_confirmation"&&current(pid)==actual&&pendingJob["commands"].toArray().isEmpty(),"unbound candidate failed to stage without writing");
                require(studio.discardPendingProposal(pendingJob["typedPendingProposalId"].toString()),"discard fixture preview failed");
                std::cerr<<mode.toStdString()<<" actual awaiting_confirmation/no-write\n";
            }else{
                const auto failed=done(job,mode=="unbound-clarify"?"awaiting_input":"failed");require(current(pid)==actual,"unbound proposal mutated project");
                require(failed["commands"].toArray().isEmpty(),"an unbound proposal created execution commands");
                if(mode!="unbound-stale")require(failed["typedProposalOnly"].toBool(),"actual no-write proposal outcome not recorded");
                std::cerr<<mode.toStdString()<<" actual failed/no-write\n";
            }
        }
        if(argc>1&&QString::fromUtf8(argv[1])=="--unbound-only")return 0;
        runTrim("known-range","把第2段视频前1秒移除",1000,3000);
        if(argc>1&&QString::fromUtf8(argv[1])=="--capture-only")return 0;
        runTrim("end-range","第2个视频只保留最末的2.5秒，原位置保持，其他素材不变。",1500,2500);
        runTrim("two-edge-range","第二个视频开头0.2秒和末尾0.5秒都剪掉，不要合并空白",200,3300);
        runTrim("wrong-target","把第2段视频前1秒移除",1000,3000,false,"target");
        runTrim("wrong-range","把第2段视频前1秒移除",1200,2800,false);
        runTrim("legacy-extra","把第2段视频前1秒移除",1000,3000,false,"given-extra");
        runTrim("unfounded-evidence","把第2段视频前1秒移除",1000,3000,false,"evidence");
        runTrim("stale-document","把第2段视频前1秒移除",1000,3000,false,"stale");
        runTrim("same-revision-drift","把第2段视频前1秒移除",1000,3000,false,"same-revision-drift");
        runTrim("unknown-authorization-field","把第2段视频前1秒移除",1000,3000,false,"unknown");
        for(auto mode:QStringList{"clarify","bad-clarify","multi-edit","caption","mute-export"}){
            // New directives use new immutable snapshots. No generated expected
            // native command is present in the POST; fixture values computed here.
            auto before=fresh(mode,"typed-loopback");const auto pid=before["id"].toString();
            QString target=cid(before,1);
            if(mode=="caption"){
                // Use actual native insertion, not a hand-built incomplete
                // row whose derived layout fields lack native defaults.
                studio.perform("subtitle",{{"text","旧价格39元"},{"startMs",1200},{"durationMs",1600}});
                before=current(pid);target=QString();
                for(auto v:before["clips"].toArray())if(v.toObject()["track"]=="subtitle")target=v.toObject()["id"].toString();
                require(!target.isEmpty(),"native caption fixture missing");
            }
            const auto prompt=mode=="caption"?QStringLiteral("把第1条字幕改为「现价23元」，只改文字，其他不动"):
                mode=="multi-edit"?QStringLiteral("第二个视频前1秒剪掉，并静音，其他不动"):
                mode=="mute-export"?QStringLiteral("不要去掉视频的画面，只让第2段无声"):QStringLiteral("把第2段视频前1秒移除");
            const auto job=pending(prompt,before);QJsonObject reply;
            if(mode=="caption")reply=proposal(before,prompt,QJsonArray{QJsonObject{{"op","caption_text"},{"clip_id",target},{"text","现价23元"}}},
                QJsonArray{field(target,{{"text","现价23元"},{"startMs",1200},{"durationMs",1600}})});
            else if(mode=="multi-edit")reply=proposal(before,prompt,QJsonArray{trim(target,1000,3000),volume(target,0)},
                QJsonArray{field(target,{{"inMs",1000},{"durationMs",3000}}),field(target,{{"volume",0}})});
            else if(mode=="mute-export")reply=proposal(before,prompt,QJsonArray{volume(target,0)},QJsonArray{field(target,{{"volume",0}})});
            else{
                reply=proposal(before,prompt,QJsonArray{},QJsonArray{});auto intent=reply["intentSpec"].toObject();intent["kind"]="clarify";
                intent["clarification"]="请确认要修改的目标";if(mode=="bad-clarify")intent["export_ticket_id"]="unexpected";
                reply["intentSpec"]=intent;
            }
            capture(mode+"-request",ep.lastPlan);capture(mode+"-reply",reply);sendResponse(reply);
            const bool accept=mode=="caption"||mode=="multi-edit"||mode=="mute-export";
            auto result=done(job,accept?"completed":mode=="clarify"?"awaiting_input":"failed");const auto after=current(pid);
            if(accept){requireReceipt(db,result,mode=="multi-edit"?2:1);ensureOther(before,after,{target});const auto c=clip(after,target);
                if(mode=="caption")require(c["text"]=="现价23元"&&c["startMs"]==1200&&c["durationMs"]==1600&&after["clips"].toArray().size()==before["clips"].toArray().size(),"existing caption replacement wrong");
                else if(mode=="multi-edit")require(c["inMs"]==1000&&c["durationMs"]==3000&&c["volume"]==0,"compound same-target edit wrong");
                else{
                    require(c["volume"]==0&&c["durationMs"]==4000&&c["startMs"]==4000,"mute changed picture timing");
                    QString out=qEnvironmentVariable("ANTCUT_PROPOSAL_OUTPUT_DIR");if(out.isEmpty())out=scratch.filePath("output");
                    QDir().mkpath(out);const auto path=out+"/structured-muted.mp4";require(!QFileInfo::exists(path),"avoid overwrite");
                    studio.exportTo(QUrl::fromLocalFile(path));awaitCondition(studio,[&]{return QFileInfo(path).size()>0&&!media.exporting();});
                    require(MediaEngine::probe(path)["durationMs"].toInteger()>=15900,"real structured export too short");
                    require(audioRms(path,.8,1)>.02&&audioRms(path,4.8,1)<.005&&audioRms(path,8.8,1)>.02,"real structured mute or protected audio failed");
                    const auto idx=indexOfId(before["assets"].toArray(),clip(before,target)["assetId"].toString());
                    require(idx>=0&&frameError(frame(path,4.8),frame(before["assets"].toArray().at(idx).toObject()["path"].toString(),.8))<12,"mute changed actual picture");
                    capture("mute-export-proof",{{"source_clip_id",target},{"duration_ms",MediaEngine::probe(path)["durationMs"]},{"target_rms",audioRms(path,4.8,1)},{"before_rms",audioRms(path,.8,1)},{"after_rms",audioRms(path,8.8,1)},{"sha256",hashFile(path)}});
                }
            }else require(after==before,"clarification wrote document");
            std::cerr<<mode.toStdString()<<" actual "<<result["status"].toString().toStdString()<<"\n";
        }
        // Independent known-class semantics; these are synthetic test
        // directives, not any supervisor-held blind question.
        auto verifyCandidate=[&](QString label,QString prompt,QJsonObject before,QJsonArray commands,QJsonArray conditions,bool accepted){
            const auto pid=before["id"].toString();const auto job=pending(prompt,before);
            auto reply=proposal(before,prompt,commands,conditions);
            capture(label+"-request",ep.lastPlan);capture(label+"-reply",reply);
            sendResponse(reply);auto result=done(job,accepted?"completed":"failed");
            if(!accepted)require(current(pid)==before,"rejected evidence-assisted candidate changed draft");
            else requireReceipt(db,result,commands.size());
            std::cerr<<label.toStdString()<<" actual "<<result["status"].toString().toStdString()<<"\n";
            return result;
        };
        for(const auto &c:QList<QPair<double,bool>>{{.6,true},{.3,false},{.9,false}}){
            auto before=fresh("relative fractional","typed-loopback");auto pid=before["id"].toString(),target=cid(before,2);
            studio.perform("volume",{{"clipId",target},{"volume",.9}});before=current(pid);
            auto result=verifyCandidate("fraction-"+QString::number(c.first),
                "第三段视频的音量减少三分之一，画面与原位置保持不变",before,
                QJsonArray{volume(target,c.first)},QJsonArray{field(target,{{"volume",c.first}})},c.second);
            if(c.second){ensureOther(before,current(pid),{target});require(clip(current(pid),target)["volume"]==.6,"relative fraction applied incorrect gain");}
        }
        for(const auto&choice:QStringList{"实际售价45元","实际售价54元"}){
            auto before=fresh("literal unquoted caption","typed-loopback");auto pid=before["id"].toString();
            studio.perform("subtitle",{{"text","旧价60元"},{"startMs",2100},{"durationMs",1400}});before=current(pid);QString target;
            for(auto v:before["clips"].toArray())if(v.toObject()["track"]=="subtitle")target=v.toObject()["id"].toString();
            require(!target.isEmpty(),"missing caption");
            const bool correct=choice=="实际售价45元";
            auto result=verifyCandidate(correct?"unquoted-caption":"unquoted-fabricated",
                "请把第一条字幕写为实际售价45元，起止时间保持原样",before,
                QJsonArray{QJsonObject{{"op","caption_text"},{"clip_id",target},{"text",choice}}},
                QJsonArray{field(target,{{"text",choice},{"startMs",2100},{"durationMs",1400}})},correct);
            if(correct){ensureOther(before,current(pid),{target});
                require(clip(current(pid),target)["text"]==choice&&clip(current(pid),target)["durationMs"]==1400&&
                    current(pid)["clips"].toArray().size()==before["clips"].toArray().size(),"literal caption moved or appended");}
        }
        for(const auto &c:QList<QPair<int,bool>>{{500,true},{3500,false}}){
            auto before=fresh("flexible bounded trim","typed-loopback");const auto pid=before["id"].toString(),target=cid(before,1);
            const auto result=verifyCandidate(c.second?"unspecified-edge":"out-of-source-edge",
                "第二段镜头缩短到2秒，其他轨道不要动",before,QJsonArray{trim(target,c.first,2000)},
                QJsonArray{field(target,{{"inMs",c.first},{"durationMs",2000}})},c.second);
            if(c.second)require(clip(current(pid),target)["inMs"]==c.first&&clip(current(pid),target)["durationMs"]==2000,"bounded source subrange incorrect");
        }
        for(const auto&c:QList<QPair<double,bool>>{{.8,true},{0,false},{1.3,false}}){
            auto before=fresh("directional adjustment","typed-loopback");const auto pid=before["id"].toString(),target=cid(before,1);
            const auto result=verifyCandidate("vague-level-"+QString::number(c.first),
                "第二段视频的声音稍微调低一些，其他不动",before,QJsonArray{volume(target,c.first)},
                QJsonArray{field(target,{{"volume",c.first}})},c.second);
            if(c.second){ensureOther(before,current(pid),{target});require(clip(current(pid),target)["volume"]==c.first,"directional adjustment incorrect");}
        }
        // Ambiguous denominator reference may be offered as a clearly
        // pending preview, never automatically applied.
        {
            auto before=fresh("ambiguous fraction preview","typed-loopback");const auto pid=before["id"].toString(),target=cid(before,1);
            const auto prompt=QStringLiteral("第二段视频的音量降到四分之一"),job=pending(prompt,before);
            sendResponse(proposal(before,prompt,QJsonArray{volume(target,.25)},QJsonArray{field(target,{{"volume",.25}})}));
            awaitCondition(studio,[&]{const auto j=db.get("jobs",job);return j["status"]=="awaiting_confirmation"||terminal(j);});
            const auto j=db.get("jobs",job);
            require(current(pid)==before&&j["status"]!="completed","ambiguous fraction auto-applied");
            if(j["status"]=="awaiting_confirmation")require(studio.discardPendingProposal(j["typedPendingProposalId"].toString()),"discard pending ambiguity");
            std::cerr<<"ambiguous fraction actual no-write\n";
        }
        for(const auto &c:QList<QPair<QString,double>>{
            {"第二段视频的音量调低一点，不改时间线",.8},
            {"第二段视频不要降低声音，请先别动",.8},
            {"第二段视频音量不减，请先给我方案",.8}}){
            auto before=fresh("global protection","typed-loopback");const auto target=cid(before,1);
            verifyCandidate("no-write-protection-"+QString::number(c.second),c.first,before,
                QJsonArray{volume(target,c.second)},QJsonArray{field(target,{{"volume",c.second}})},false);
        }
        for(const auto&prompt:QStringList{"把第2段视频前1秒移除，原声不要动","第二段视频开头1秒去掉，别动声音","把第2段视频前1秒移除，淡入淡出保持原样"}){
            auto before=fresh("protected attached audio or fade","typed-loopback");const auto target=cid(before,1);
            verifyCandidate("protected-attached-media",prompt,before,QJsonArray{trim(target,1000,3000)},
                QJsonArray{field(target,{{"inMs",1000},{"durationMs",3000}})},false);
        }
        // Query uses the same no-answer packet, and cannot carry mutations.
        auto before=fresh("explicit read-only proposal","typed-loopback");const auto pid=before["id"].toString();
        const QString query=QStringLiteral("请问怎么删除第二段视频？我先不执行");
        const auto job=pending(query,before);auto response=proposal(before,query,QJsonArray{},QJsonArray{});
        auto intent=response["intentSpec"].toObject();intent["kind"]="query";response["intentSpec"]=intent;response["reply"]="选中目标片段后按 Delete。";
        sendResponse(response);const auto answer=done(job,"completed");require(answer["typedReadOnlyAnswer"].toBool()&&current(pid)==before,"query mutated or lost read-only outcome");
        std::cerr<<"explicit query actual completed/no-write\n";
        return 0;
    }catch(const std::exception &e){std::cerr<<"structured proposal: "<<e.what()<<"\n";return 1;}
}
