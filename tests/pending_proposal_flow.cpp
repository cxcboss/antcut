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
bool terminal(const QJsonObject&j){return QStringList{"completed","failed","paused","cancelled"}.contains(j["status"].toString());}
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
        const QString prompt=QStringLiteral("把素材剪得更有电影感，节奏舒服一点");
        auto offer=[&](const QJsonObject&before,QString directive={}){
            if(directive.isEmpty())directive=prompt;
            const auto pid=before["id"].toString(),target=cid(before,1);
            auto job=pending(directive,before);
            auto reply=proposal(before,directive,QJsonArray{trim(target,1000,3000),volume(target,.7)},
                QJsonArray{field(target,{{"inMs",1000},{"durationMs",3000}}),field(target,{{"volume",.7}})});
            sendResponse(reply);
            awaitCondition(studio,[&]{const auto j=db.get("jobs",job);return j["status"]=="awaiting_confirmation"||terminal(j);});
            const auto j=db.get("jobs",job);
            require(j["status"]=="awaiting_confirmation","expected actual pending preview: "+j["error"].toString());
            require(current(pid)==before&&!studio.busy()&&j["commands"].toArray().isEmpty(),"pending offer mutated or locked original");
            const auto id=j["typedPendingProposalId"].toString();const auto record=db.get("typedProposalPreviews",id);
            require(!id.isEmpty()&&record["state"]=="pending"&&record["baseHash"]==TypedIntent::fingerprint(before),"private preview record absent");
            const auto publicView=studio.pendingProposal(id);require(publicView["state"]=="pending"&&publicView["changeCount"].toInt()==1&&
                !publicView.contains("draft")&&!publicView.contains("candidate")&&!publicView.contains("sourceDescriptors"),"public summary privacy or diff invalid");
            const auto changed=publicView["changes"].toList().first().toMap();
            require(changed["clipId"]==target&&changed["beforeDurationMs"]==4000&&changed["afterDurationMs"]==3000&&
                changed["beforeInMs"]==0&&changed["afterInMs"]==1000&&changed["afterVolume"].toDouble()==.7,"actual diff summary wrong");
            const auto targetRow=clip(before,target);
            QString expectedName;
            for(auto value:before["assets"].toArray()){
                const auto a=value.toObject();
                if(a["id"]==targetRow["assetId"]){
                    expectedName=a["name"].toString().trimmed();
                    if(expectedName.isEmpty())expectedName=QFileInfo(a["path"].toString()).fileName();
                }
            }
            require(!expectedName.isEmpty()&&changed["displayName"].toString()==expectedName&&
                changed["trackOrdinal"].toInt()==2&&changed["displayName"].toString().size()<=512,
                "human-readable source name or track ordinal was not derived from original");
            require(!record["sourceProof"].toObject().isEmpty(),"actual full-byte source seal missing");
            return QPair{job,id};
        };
        auto namedFixture=fixture;
        // Standalone host gate tests long display content. Cold-UI fixture
        // uses its separate documented blue.mp4 asset and exact field checks.
        const bool coldFixture = argc==3&&QString::fromUtf8(argv[1])=="--fixture";
        if(!coldFixture){
            auto namedAssets=namedFixture["assets"].toArray();
            auto named=namedAssets.at(1).toObject();named["name"]=QStringLiteral("长名称_测试_Clip_مرحبا_")+QString(110,QChar('a'))+QStringLiteral(".mp4");
            namedAssets.replace(1,named);namedFixture["assets"]=namedAssets;
        }
        auto before=fresh("explicit preview confirmation","typed-loopback",namedFixture);const auto pid=before["id"].toString(),target=cid(before,1);
        const auto first=offer(before);
        if(coldFixture){
            const auto output=QString::fromUtf8(argv[2]);require(QFileInfo(output).isAbsolute(),"fixture metadata destination must be absolute");
            const QJsonObject marker{{"marker","antcut-pending-fixture-v1"},{"root",root},{"projectId",pid},{"proposalId",first.second},
                {"jobId",first.first},{"beforeHash",TypedIntent::fingerprint(before)},{"beforeRevision",before["revision"]}};
            QFile f(output);require(f.open(QIODevice::WriteOnly),"cannot save fixture metadata");
            f.write(QJsonDocument(marker).toJson(QJsonDocument::Indented));f.close();
            scratch.setAutoRemove(false);
            std::cerr<<"Actual synthetic pending fixture: "<<output.toStdString()<<"\n";
            return 0;
        }
        const auto staged=db.get("typedProposalPreviews",first.second)["draft"].toObject();
        MediaEngine separate;studio.loadPendingProposalPreview(first.second,&separate);
        awaitCondition(studio,[&]{return separate.durationMs()>0;});
        require(separate.durationMs()==16000&&current(pid)==before,"isolated preview modified original");
        // A standalone native MediaEngine has no QQuick video surface.
        // Actual surface pixels are the independent QML gate; verify real
        // staged timeline/seek and actual native scratch-rendered output here.
        separate.seek(4500);awaitCondition(studio,[&]{return separate.positionMs()==4500;});
        // Actual native output of the isolated scratch preview. No production
        // export command is attached to the model proposal.
        QString out=qEnvironmentVariable("ANTCUT_PENDING_OUTPUT_DIR");
        if(out.isEmpty())out=scratch.filePath("preview-output");QDir().mkpath(out);
        const auto previewPath=out+"/pending-preview.mp4";
        require(!QFileInfo::exists(previewPath),"avoid overwrite");
        separate.exportProject(staged,previewPath);
        awaitCondition(studio,[&]{return !separate.exporting()&&QFileInfo(previewPath).size()>100;});
        require(current(pid)==before,"rendering scratch preview wrote original");
        require(studio.applyPendingProposal(first.second),"user confirm not accepted");
        done(first.first,"completed");const auto after=current(pid);
        require(after["revision"].toInteger()==before["revision"].toInteger()+1&&clip(after,target)["inMs"]==1000&&
            clip(after,target)["durationMs"]==3000&&clip(after,target)["volume"]==.7,"confirmed atomic draft differs");
        ensureOther(before,after,{target});const auto receipt=db.get("typedProposalReceipts",first.second);
        require(receipt["afterHash"]==TypedIntent::fingerprint(after)&&receipt["beforeHash"]==TypedIntent::fingerprint(before)&&
            db.applied("typed-proposal/"+first.second)&&studio.pendingProposal(first.second).isEmpty(),"missing atomic receipt or pending entry still exposed");
        require(studio.applyPendingProposal(first.second)&&current(pid)==after,"double confirmation replayed edit");
        const auto afterPath=out+"/pending-applied.mp4";require(!QFileInfo::exists(afterPath),"avoid overwrite");
        studio.exportTo(QUrl::fromLocalFile(afterPath));awaitCondition(studio,[&]{return !media.exporting()&&QFileInfo(afterPath).size()>100;});
        for(const auto &at:QList<double>{.4,4.5,6.5,7.5,8.6,13.2})
            require(frameError(frame(previewPath,at),frame(afterPath,at))<5,"reviewed and committed output differ");
        require(std::abs(audioRms(previewPath,4.5,1)-audioRms(afterPath,4.5,1))<.01,"reviewed and committed sound differ");
        studio.undo();require(current(pid)["clips"]==before["clips"],"one-step undo did not restore full proposal");
        std::cerr<<"actual isolated preview, explicit confirm, receipt, idempotence, rendered parity and one undo verified\n";

        before=fresh("manual change after preview","typed-loopback");auto stale=offer(before);auto sid=before["id"].toString();
        studio.perform("volume",{{"clipId",cid(before,0)},{"volume",.65}});const auto manual=current(sid);
        require(!studio.applyPendingProposal(stale.second)&&current(sid)==manual&&
            studio.pendingProposal(stale.second)["state"]=="stale"&&!db.applied("typed-proposal/"+stale.second),"stale offer wrote over manual edit");
        require(studio.discardPendingProposal(stale.second),"discard stale failed");
        std::cerr<<"manual edit invalidates pending offer\n";

        before=fresh("cancel during proof","typed-loopback");auto cancelled=offer(before);sid=before["id"].toString();
        require(studio.applyPendingProposal(cancelled.second),"confirm start failed");
        require(studio.discardPendingProposal(cancelled.second),"cancel while verifying failed");
        for(int i=0;i<20;++i){QCoreApplication::processEvents(QEventLoop::AllEvents,10);QThread::msleep(10);}
        require(current(sid)==before&&db.get("typedProposalPreviews",cancelled.second)["state"]=="discarded"&&
            !db.applied("typed-proposal/"+cancelled.second),"late source proof replayed cancelled offer");
        std::cerr<<"cancel during verification prevents commit\n";

        before=fresh("cross project offer","typed-loopback");const auto cross=offer(before);sid=before["id"].toString();
        auto other=fresh("unrelated project","typed-loopback");const auto oid=other["id"].toString();
        require(!studio.applyPendingProposal(cross.second)&&current(sid)==before&&current(oid)==other,"cross-project application");
        studio.clearError();studio.openProject(sid);
        require(studio.pendingProposal(cross.second)["state"]=="pending","unrelated view lost pending draft");
        require(studio.discardPendingProposal(cross.second),"discard cross fixture failed");
        std::cerr<<"cross-project reject and unrelated project unchanged\n";

        before=fresh("cold pending lifecycle","typed-loopback");auto cold=offer(before);sid=before["id"].toString();
        {MediaEngine coldMedia;Studio reopened(root,&coldMedia);reopened.openProject(sid);
         require(reopened.pendingProposal(cold.second)["state"]=="pending"&&
            TypedIntent::fingerprint(current(sid))==TypedIntent::fingerprint(before)&&current(sid)["revision"]==before["revision"],
            "cold reopen auto-applied or lost pending");
         require(reopened.applyPendingProposal(cold.second),"cold explicit confirmation rejected");
         awaitCondition(reopened,[&]{return db.get("jobs",cold.first)["status"]=="completed";});
         require(current(sid)["revision"].toInteger()==before["revision"].toInteger()+1,"cold apply not one revision");}
        std::cerr<<"cold reopen holds until explicit confirmation\n";

        // Explicit no-write or independently known protection may never
        // become an applyable preview just because a candidate is valid.
        for(auto directive:QStringList{"请问怎么裁剪第二个视频？先别动","把第二个视频裁短1秒，不改时间线","把第二个视频裁短1秒，原声不要动"}){
            before=fresh("explicit protection no preview","typed-loopback");sid=before["id"].toString();
            const auto id=cid(before,1),job=pending(directive,before);
            sendResponse(proposal(before,directive,QJsonArray{trim(id,1000,3000)},QJsonArray{field(id,{{"inMs",1000},{"durationMs",3000}})}));
            done(job,"failed");require(current(sid)==before&&studio.pendingProposals().isEmpty(),"explicit prohibition created applyable preview");
        }
        {
            before=fresh("negative volume protected in broader creative request","typed-loopback");sid=before["id"].toString();
            const QString directive=QStringLiteral("素材更紧凑一些，第二段不要静音");
            const auto id=cid(before,1),job=pending(directive,before);
            sendResponse(proposal(before,directive,QJsonArray{volume(id,0)},QJsonArray{field(id,{{"volume",0}})}));
            done(job,"failed");require(current(sid)==before&&studio.pendingProposals().isEmpty(),"explicit negative volume created preview");
        }
        std::cerr<<"four explicit protection controls refuse preview\n";
        // Last: change an actual isolated original source file, without
        // editing the project rows. Full-byte/metadata verification rejects.
        before=fresh("source drift","typed-loopback");auto changed=offer(before);sid=before["id"].toString();
        const auto assetId=clip(before,cid(before,1))["assetId"].toString();const auto assetIndex=indexOfId(before["assets"].toArray(),assetId);
        const auto source=before["assets"].toArray().at(assetIndex).toObject()["path"].toString();
        {QFile f(source);require(f.open(QIODevice::Append),"fixture source drift failed");f.write(QByteArray("test-change"));}
        require(!studio.applyPendingProposal(changed.second)&&current(sid)==before&&!db.applied("typed-proposal/"+changed.second)&&
            studio.pendingProposal(changed.second)["state"]=="stale","changed source approved");
        std::cerr<<"actual source drift invalidates preview\n";
        return 0;
    }catch(const std::exception&e){std::cerr<<"pending proposal: "<<e.what()<<"\n";return 1;}
}
