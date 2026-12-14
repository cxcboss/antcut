// Actual Studio::send on scratch SQLite and real synthetic sources. No live
// provider accesses: local resolver or loopback existing API helper only.
#define main previous_chat_routing_main
#include "chat_routing.cpp"
#undef main
#include "typedintent.h"
#include "typedintentsession.h"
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
#include <memory>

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
        require(TypedIntent::enabled(),"explicit pilot flag needed");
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
            require(QProcess::execute("ffmpeg",{"-nostdin","-v","error","-f","lavfi","-i",QString("color=%1:s=320x180:r=30:d=2").arg(colors[i]),
                "-f","lavfi","-i",QString("sine=frequency=%1:sample_rate=48000:duration=2").arg(300+100*i),
                "-c:v",encoder,"-pix_fmt","yuv420p","-c:a","aac","-t","2",p})==0,"fixture generation failed");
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
        QJsonArray normalized;for(int i=0;i<4;++i){auto c=clipAt(fixture,i);c["startMs"]=i*2000;c["durationMs"]=2000;c["inMs"]=0;normalized.append(c);}fixture["clips"]=normalized;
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
            if(ep.lastPlan.contains("conversation")||ep.lastPlan.contains("history")||ep.lastPlan.contains("memories"))
                std::cerr<<"TYPED_DIAG unexpected context keys "<<ep.lastPlan.keys().join(",").toStdString()<<"\n";
            require(!ep.lastPlan.contains("conversation")&&!ep.lastPlan.contains("history")&&!ep.lastPlan.contains("memories"),"irrelevant private context leaked");
            for(auto v:ep.lastPlan["project"].toObject()["assets"].toArray())require(!v.toObject().contains("path"),"source file paths leaked");
            return j;
        };
        auto acceptedPayload=[&](bool withSpec=true){
            const auto contract=ep.lastPlan["typedIntentContract"].toObject();
            QJsonObject response{{"reply","fixture proposal includes no completion authority"},{"commands",contract["nativeCommands"]},{"suggestedProjectName","wrong auto title"}};
            if(withSpec)response["intentSpec"]=contract["intentSpec"];return response;
        };
        struct Case{QString prompt,type;int target;int in,length;double gain;};
        const QList<Case> cases{
            {"删除第2段视频时只剪掉后1秒","trim",1,0,1000,0},
            {"不要去掉视频的画面，只让第2段无声","volume",1,0,2000,0},
            {"把第2段视频前1秒移除","trim",1,1000,1000,0},
            {"第3段裁成1.2秒，但第2段不动","trim",2,0,1200,0},
            {"第3段视频保留1.5秒，末尾不配乐","trim",2,0,1500,0},
            {"删除第2段视频 (不是第3段)","remove",1,0,0,0},
            {"把第２个视频静音","volume",1,0,2000,0},
            {"把第2个视频音量调到50%，不是删除","volume",1,0,2000,.5},
            {"删除第3段开头200毫秒","trim",2,200,1800,0}
        };
        int complex=0,clarified=0,acceptedRemote=0,rejectedRemote=0;QJsonArray events;
        for(const auto &c:cases){
            auto before=fresh("complex "+QString::number(complex+1));const auto pid=before["id"].toString(),target=cid(before,c.target);
            const auto j=local(c.prompt,before);auto after=current(pid);requireReceipt(db,j,1);ensureOther(before,after,{target});
            require(after["revision"].toInteger()==before["revision"].toInteger()+1,"not exactly one saved transaction");
            const auto actual=clip(after,target);
            if(c.type=="trim")require(actual["inMs"]==c.in&&actual["durationMs"]==c.length,"incorrect trimmed range");
            else if(c.type=="volume")require(actual["volume"].toDouble()==c.gain&&actual["durationMs"]==clip(before,target)["durationMs"],"incorrect original sound");
            else require(actual.isEmpty(),"wrong clip removed");
            require(TypedIntent::fingerprint(current(originalID))==rootHash,"unrelated project changed");
            events.append(QJsonObject{{"prompt",c.prompt},{"result","actual_native_edit"}});++complex;
            std::cerr<<"local complex "<<complex<<" verified\n";
        }
        // Compose complete target/action/range/constraint lexemes in
        // alternate word orders, including independently authored corpus.
        const QList<Case> composedCases{
            {"删除第二个视频开头1秒","trim",1,1000,1000,0},
            {"把第2段视频开头1秒删除","trim",1,1000,1000,0},
            {"第3段视频删除最后1秒","trim",2,0,1000,0},
            {"把第2段末尾1秒移除","trim",1,0,1000,0},
            {"删除第2段视频里的原声","volume",1,0,2000,0},
            {"删除第2段视频的原音","volume",1,0,2000,0},
            {"第3个视频保留第1秒","trim",2,0,1000,0},
            {"第三段视频删除第一秒","trim",2,1000,1000,0},
            {"删除第二段视频的声音","volume",1,0,2000,0},
            {"把第2个视频最后一秒剪掉","trim",1,0,1000,0},
            {"第2段视频只保留后半段","trim",1,1000,1000,0},
            {"别删除第3段，删除第2段","remove",1,0,0,0},
            {"不用删除视频，把第2段静音","volume",1,0,2000,0},
            // Unseen compositions using the same reusable lexemes.
            {"帮我把第四个镜头结尾250毫秒剪掉","trim",3,0,1750,0},
            {"剪掉第三段镜头起始500毫秒","trim",2,500,1500,0},
            {"第二段视频只保留前半部分","trim",1,0,1000,0},
            {"把第四段视频保留后0.75秒","trim",3,1250,750,0},
            {"不要删除第二段，第三段视频删掉前0.4秒","trim",2,400,1600,0},
            {"请删除第四段镜头的原声音频","volume",3,0,2000,0}
        };
        int composed=0;
        for(const auto &c:composedCases){
            const auto before=fresh(QString("compose %1").arg(composed));const auto pid=before["id"].toString(),targetId=cid(before,c.target);
            auto j=local(c.prompt,before);auto after=current(pid);requireReceipt(db,j,1);ensureOther(before,after,{targetId});
            const auto actual=clip(after,targetId);
            if(c.type=="trim")require(actual["inMs"]==c.in&&actual["durationMs"]==c.length,"composed trim wrong");
            else if(c.type=="volume")require(actual["volume"].toDouble()==c.gain&&actual["durationMs"]==clip(before,targetId)["durationMs"],"composed original sound wrong");
            else require(actual.isEmpty(),"composed removed wrong clip");
            ++composed;
        }
        // Cartesian composition probe of tokenized grammar; this is
        // deterministic author-generated coverage, not external-model quality.
        int composedProbe=0;
        for(int ord:{1,2,4})for(auto edge:QStringList{"前","开头","起始"})for(int placement:{0,1,2}){
            const auto target=QString("第%1段镜头").arg(ord),range=edge+"250毫秒";
            const auto prompt=placement==0?"删除"+target+range:placement==1?"把"+target+range+"剪掉":target+"移除"+range;
            const auto basis=TypedIntent::freeze(prompt,fixture,newId(),{},0);
            require(basis["state"]=="bound",QString("composed lexical probe failed: ")+prompt);
            const auto reply=TypedIntent::request(basis,TypedIntent::initialIntent(basis),{{"kind","validate"}});
            require(reply["ok"].toBool(),"composed lexical probe not validated");
            const auto commands=TypedIntent::nativeCommands(reply["result"].toObject());
            require(commands==QJsonArray{QJsonObject{{"type","trim"},{"clipId",cid(fixture,ord-1)},{"inMs",250},{"durationMs",1750}}},
                QString("composed lexical probe projected wrong range: ")+prompt);++composedProbe;
        }
        for(auto source:QStringList{"原音","原声","声音"})for(int ord:{2,3}){
            const auto prompt=QString("把第%1段镜头的%2去掉").arg(ord).arg(source);
            const auto basis=TypedIntent::freeze(prompt,fixture,newId(),{},0);
            const auto reply=TypedIntent::request(basis,TypedIntent::initialIntent(basis),{{"kind","validate"}});
            require(basis["state"]=="bound"&&reply["ok"].toBool()&&
                TypedIntent::nativeCommands(reply["result"].toObject())==QJsonArray{QJsonObject{{"type","volume"},{"clipId",cid(fixture,ord-1)},{"volume",0}}},
                "original audio-property lexical composition wrong");++composedProbe;
        }
        for(const auto &prompt:QStringList{"别删除第2段，删除第2段","不用删除视频，删除第2段","第2段视频淡入1秒，淡入0.5秒",
                    "第四段视频开头2秒删除","删除第2段视频开头2000000秒","第2段视频淡入1.5秒，淡出1秒","第2段静音，第2段视频保留1秒，其他不动"}){
            const auto basis=TypedIntent::freeze(prompt,fixture,newId(),{},0);
            require(basis["state"]=="clarify"&&!basis.contains("intent"),QString("contradictory/range lexical probe bound: ")+prompt);++composedProbe;
        }
        int referenceClarity=0;
        auto refBase=fresh("no previous reference");
        local("把刚才的第2段视频静音",refBase,"failed");
        require(TypedIntent::fingerprint(current(refBase["id"].toString()))==TypedIntent::fingerprint(refBase),"historical ordinal without anchor wrote");
        ++referenceClarity;
        auto previous=fresh("unique reference");const auto refId=previous["id"].toString();
        auto pjob=local("把第2个视频音量调到50%，不是删除",previous);
        auto refCurrent=current(refId);
        pjob=local("把刚才的第2段视频静音",refCurrent);requireReceipt(db,pjob,1);
        require(clip(current(refId),cid(previous,1))["volume"]==0,"historical explicit target mismatch");
        refCurrent=current(refId);
        pjob=local("把它音量调到50%",refCurrent);requireReceipt(db,pjob,1);
        require(clip(current(refId),cid(previous,1))["volume"]==.5,"pronoun did not bind verified prior target");
        refCurrent=current(refId);
        local("把刚才的第3段视频静音",refCurrent,"failed");
        require(TypedIntent::fingerprint(current(refId))==TypedIntent::fingerprint(refCurrent),"inconsistent historical ordinal wrote");++referenceClarity;
        previous=fresh("changed reference");
        local("把第2个视频音量调到50%，不是删除",previous);
        // The fresh-turn reference is invalid only when its own row/source
        // changed. Separate scope_grounding_flow proves unrelated rows survive.
        studio.perform("volume",{{"clipId",cid(previous,1)},{"volume",.6}});refCurrent=current(previous["id"].toString());
        local("把它静音",refCurrent,"failed");
        require(TypedIntent::fingerprint(current(previous["id"].toString()))==TypedIntent::fingerprint(refCurrent),"stale historical target wrote");++referenceClarity;
        previous=fresh("multiple target prior");
        local("第2段静音，第3段裁成1.2秒，其他不动",previous);refCurrent=current(previous["id"].toString());
        local("把它音量调到50%",refCurrent,"failed");
        require(TypedIntent::fingerprint(current(previous["id"].toString()))==TypedIntent::fingerprint(refCurrent),"multiple historical targets guessed");++referenceClarity;
        for(const auto &prompt:QStringList{"怎样删除第2段视频开头1秒","删除第2段视频前1秒是否可行？","不要删除第2段视频开头1秒","只演示第2段视频淡入1秒","假如第3段视频删除最后1秒","第2段视频开头1秒删除的教程","「删除第3段视频原声」这句话"}){
            require(!TypedIntent::mightHandle(prompt),"non-directive atom authorized a write");
        }
        std::cerr<<"composed explicit "<<composed<<" and reference boundaries verified\n";
        for(auto prompt:QStringList{"把第3段视频开始处静音0.5秒","删除第1个视频的前2帧","选中的第2段视频静音"}){
            const auto before=fresh("ambiguous "+QString::number(clarified));const auto j=local(prompt,before,"failed");
            require(j["commands"].toArray().isEmpty()&&TypedIntent::fingerprint(current(before["id"].toString()))==TypedIntent::fingerprint(before),"clarification wrote a draft");
            events.append(QJsonObject{{"prompt",prompt},{"result","clarify_without_write"}});++clarified;
        }
        // Independent supervisor boundary: a timeline trim is not a source
        // offset at non-unit speed. The v1 Rust contract must fail closed.
        int nonUnitTimingClarified=0;
        for (const double speed : {2.0, 0.5}) {
            auto altered=fixture;
            auto rows=altered["clips"].toArray();
            auto timed=rows.at(2).toObject();
            timed["speed"]=speed;
            const auto playback= speed > 1.0 ? 750 : 2000;
            timed["durationMs"]=playback;
            timed["sourceDurationMs"]=qRound64(playback*speed);
            rows[2]=timed; altered["clips"]=rows;
            auto before=fresh("independent variable-speed trim", "local", altered);
            const auto pid=before["id"].toString();
            require(clipAt(before,2)["speed"].toDouble()==speed,"variable speed fixture was not retained");
            auto job=local("删除第3段开头200毫秒",before,"failed");
            require(job["commands"].toArray().isEmpty()&&
                    TypedIntent::fingerprint(current(pid))==TypedIntent::fingerprint(before),
                    "non-unit playback incorrectly authorized a source-range write");
            ++nonUnitTimingClarified;
        }
        std::cerr<<"non-unit playback timing clarified "<<nonUnitTimingClarified<<" / 2\n";
        auto multilane=fixture;auto c=clipAt(multilane,1);c["videoLane"]="overlay";auto clips=multilane["clips"].toArray();clips[1]=c;multilane["clips"]=clips;
        auto before=fresh("two video tracks","local",multilane);local("把第２个视频静音",before,"failed");
        require(TypedIntent::fingerprint(current(before["id"].toString()))==TypedIntent::fingerprint(before),"ambiguous multiple lanes wrote");++clarified;
        auto sameName=fixture;auto assets=sameName["assets"].toArray();for(int i=0;i<2;++i){auto a=assets[i].toObject();a["name"]="森林";assets[i]=a;}sameName["assets"]=assets;
        before=fresh("duplicate source names","local",sameName);local("删除名为森林的镜头",before,"failed");
        require(TypedIntent::fingerprint(current(before["id"].toString()))==TypedIntent::fingerprint(before),"ambiguous name wrote");++clarified;

        // Exact named target with a unique imported source (contrast to duplicate-name case).
        auto uniqueName=fixture;
        auto uniqueAssets=uniqueName["assets"].toArray();
        auto namedAsset=uniqueAssets.first().toObject();namedAsset["name"]="唯一森林";uniqueAssets[0]=namedAsset;uniqueName["assets"]=uniqueAssets;
        auto namedBefore=fresh("unique named source","local",uniqueName);QString namedId;
        for(auto v:namedBefore["clips"].toArray()){auto c=v.toObject();if(c["assetId"]==namedAsset["id"])namedId=c["id"].toString();}
        require(!namedId.isEmpty(),"unique target unavailable");
        auto namedJob=local("删除名为唯一森林的镜头",namedBefore);requireReceipt(db,namedJob,1);
        auto namedAfter=current(namedBefore["id"].toString());ensureOther(namedBefore,namedAfter,{namedId});
        require(clip(namedAfter,namedId).isEmpty(),"unique named clip not removed");
        std::cerr<<"clarifications "<<clarified<<" verified\n";
        // Existing provider flow, one ordinary loopback call. Candidate is
        // optional but every native command must exactly match owner scope.
        for(bool withSpec:{true,false}){
            const auto b=fresh("valid typed provider","typed-loopback");const auto target=cid(b,1);const auto requests=ep.models.size();
            auto jid=pending("不要去掉视频的画面，只让第2段无声",b);sendResponse(acceptedPayload(withSpec));
            auto j=done(jid,"completed");requireReceipt(db,j,1);auto after=current(b["id"].toString());
            ensureOther(b,after,{target});require(clip(after,target)["volume"]==0&&ep.models.size()==requests+1,"provider route retried or wrong mutation");++acceptedRemote;std::cerr<<"provider accepted "<<acceptedRemote<<" verified\n";
        }
        for(int scenario=0;scenario<8;++scenario){
            const auto b=fresh("rejected typed provider","typed-loopback");const auto requests=ep.models.size();
            auto jid=pending("把第2个视频音量调到50%，不是删除",b);auto pay=acceptedPayload();
            if(scenario==0){auto cmds=pay["commands"].toArray();auto first=cmds[0].toObject();first["clipId"]=cid(b,0);cmds[0]=first;pay["commands"]=cmds;}
            if(scenario==1){auto cmds=pay["commands"].toArray();cmds.append(QJsonObject{{"type","rename"},{"name","extra unapproved"}});pay["commands"]=cmds;}
            if(scenario==2){auto spec=pay["intentSpec"].toObject();auto ids=spec["target_ids"].toArray();ids.append(ids.first());spec["target_ids"]=ids;pay["intentSpec"]=spec;}
            if(scenario==3){auto spec=pay["intentSpec"].toObject();auto bind=spec["binding"].toObject();bind["project_id"]="another project";spec["binding"]=bind;pay["intentSpec"]=spec;}
            if(scenario==5){auto cmds=pay["commands"].toArray();cmds.append(cmds.first());pay["commands"]=cmds;}
            if(scenario==6){auto spec=pay["intentSpec"].toObject();auto bind=spec["binding"].toObject();bind["revision"]=bind["revision"].toInteger()+1;spec["binding"]=bind;pay["intentSpec"]=spec;}
            if(scenario==7){auto spec=pay["intentSpec"].toObject();auto cmd=spec["commands"].toArray().first().toObject();cmd["gain"]=.3;spec["commands"]=QJsonArray{cmd};pay["intentSpec"]=spec;}
            if(scenario==4)ep.answer(5,0,"not valid JSON");else sendResponse(pay);
            done(jid,"failed");
            require(TypedIntent::fingerprint(current(b["id"].toString()))==TypedIntent::fingerprint(b)&&ep.models.size()==requests+1,"rejected provider wrote or paid retry");++rejectedRemote;std::cerr<<"provider rejection "<<rejectedRemote<<" verified\n";
        }
        {
            auto b=fresh("same revision external write","typed-loopback");
            auto job=pending("把第2个视频音量调到50%，不是删除",b);
            // Simulate a legacy/external writer that forgot to bump revision.
            const auto pid=b["id"].toString();auto altered=b;
            auto all=altered["clips"].toArray();auto first=all[0].toObject();first["volume"]=.31;all[0]=first;altered["clips"]=all;
            db.saveDocument(altered);sendResponse(acceptedPayload());done(job,"failed");
            require(TypedIntent::fingerprint(current(pid))==TypedIntent::fingerprint(altered),"same-revision stale overwrite");
        }
        {
            // Replacement of a synthetic copy is an external negative control;
            // never modify any of the four original fixtures.
            auto external=fixture;const auto assetId=clipAt(external,1)["assetId"].toString();
            auto all=external["assets"].toArray();const auto index=indexOfId(all,assetId);require(index>=0,"external fixture asset");
            auto a=all[index].toObject();const auto path=scratch.filePath("external-medium.mp4");
            require(QFile::copy(a["path"].toString(),path),"copy external fixture");
            a["path"]=path;a["contentSignature"]=analysisFileSignature(path);a["size"]=QFileInfo(path).size();all[index]=a;external["assets"]=all;
            const auto b=fresh("source changed in place","typed-loopback",external);
            auto job=pending("把第2个视频音量调到50%，不是删除",b);QFile change(path);
            require(change.open(QIODevice::Append)&&change.write("test",4)==4,"external synthetic mutation");change.close();
            sendResponse(acceptedPayload());done(job,"failed");
            require(TypedIntent::fingerprint(current(b["id"].toString()))==TypedIntent::fingerprint(b),"external replacement reused stale source");
        }
        // The real helper may sanitize old command keys. Never accept a
        // cleaned authorized command if the actual raw provider action differs.
        QJsonArray rawFailures;
        for(int scenario=0;scenario<3;++scenario){
            const auto b=fresh("raw projection validation","typed-loopback");
            const auto requests=ep.models.size();
            auto job=pending("删除第2段视频 (不是第3段)",b);auto pay=acceptedPayload();
            if(scenario!=0){
                const auto pristine=pay["commands"].toArray();auto bad=pristine.first().toObject();
                if(scenario==1)bad["ripple"]=true;else bad["unknownField"]="discarded by old sanitizer";
                pay["commands"]=QJsonArray{bad};pay["typedRawCommands"]=pristine; // deceptive model's forged envelope
            }
            sendResponse(pay);auto result=done(job,scenario==0?"completed":"failed");
            require(ep.models.size()==requests+1,"typed raw validation added retry");
            if(scenario==0){requireReceipt(db,result,1);ensureOther(b,current(b["id"].toString()),{cid(b,1)});require(clip(current(b["id"].toString()),cid(b,1)).isEmpty(),"legitimate raw remove failed");++acceptedRemote;}
            else{
                require(TypedIntent::fingerprint(current(b["id"].toString()))==TypedIntent::fingerprint(b),"deceptive raw command mutated");
                rawFailures.append(result["error"]);++rejectedRemote;
            }
        }
        require(std::any_of(rawFailures.begin(),rawFailures.end(),[](auto v){return v.toString().contains("原始模型操作超出要求");}),"missing actual host raw projection rejection");
        // One ordinary existing API proposal for the new composed fade;
        // raw or typed provider fields cannot alter the user's audio.
        for(int scenario=0;scenario<3;++scenario){
            const auto b=fresh("composed fade provider","typed-loopback");const auto calls=ep.models.size();
            auto job=pending("第二段镜头淡入1秒，淡出0.5秒",b);auto payload=acceptedPayload();
            if(scenario==1){
                auto command=payload["commands"].toArray().first().toObject();
                command["audioFadeInMs"]=800;payload["commands"]=QJsonArray{command};
            }else if(scenario==2){
                auto intent=payload["intentSpec"].toObject();
                auto command=intent["commands"].toArray().first().toObject();
                command["clip_id"]=cid(b,0);intent["commands"]=QJsonArray{command};payload["intentSpec"]=intent;
            }
            sendResponse(payload);const auto result=done(job,scenario?"failed":"completed");
            require(ep.models.size()==calls+1,"composed fade added provider request");
            if(!scenario){
                requireReceipt(db,result,1);auto after=current(b["id"].toString());ensureOther(b,after,{cid(b,1)});
                require(clip(after,cid(b,1))["fadeInMs"]==1000&&clip(after,cid(b,1))["fadeOutMs"]==500,"composed provider fade not applied");++acceptedRemote;
            }else{
                require(TypedIntent::fingerprint(current(b["id"].toString()))==TypedIntent::fingerprint(b),"unauthorized composed fade mutated");++rejectedRemote;
            }
        }
        // True actual no-op returns already satisfied, no call or revision.
        before=fresh("real already-satisfied","local");auto jid=start("不要去掉视频的画面，只让第2段无声",before["id"].toString());done(jid,"completed");
        auto muted=current(before["id"].toString());studio.setActiveConnectionId("typed-loopback");const auto noopCalls=ep.models.size();
        jid=start("不要去掉视频的画面，只让第2段无声",before["id"].toString());auto noop=done(jid,"completed");
        require(noop["typedAlreadySatisfied"].toBool()&&noop["commands"].toArray().isEmpty()&&
            TypedIntent::fingerprint(current(before["id"].toString()))==TypedIntent::fingerprint(muted)&&ep.models.size()==noopCalls,"fake completion/noop");
        // Actual older receipt-less marker after plan acceptance must block
        // replay despite an intact current revision.
        before=fresh("legacy typed marker","typed-loopback");jid=pending("把第2个视频音量调到50%，不是删除",before);sendResponse(acceptedPayload());
        awaitCondition(studio,[&]{return db.get("jobs",jid)["stage"]=="execute";});
        auto j=db.get("jobs",jid);auto key=jid+"/"+j["commands"].toArray().first().toObject()["stepId"].toString();
        db.markApplied(key);done(jid,"failed");
        require(TypedIntent::fingerprint(current(before["id"].toString()))==TypedIntent::fingerprint(before),"unknown receipt replayed");

        std::cerr<<"no-op and legacy receipt verified\n";
        // Plan acceptance itself must never persist a completion reply.
        before=fresh("accept then cancel before any write","local");
        jid=start("把第2个视频音量调到50%，不是删除",before["id"].toString());
        awaitCondition(studio,[&]{return db.get("jobs",jid)["stage"]=="execute";});
        require(db.get("jobs",jid)["reply"].toString().isEmpty(),"premature success at acceptance");
        studio.cancelJob(jid);auto cancelledBefore=done(jid,"cancelled");
        require(cancelledBefore["reply"].toString().isEmpty()&&cancelledBefore["phase"]=="已取消"&&
            TypedIntent::fingerprint(current(before["id"].toString()))==TypedIntent::fingerprint(before),"cancel-before-write claimed success");
        before=fresh("accept then human edit","local");
        jid=start("把第2个视频音量调到50%，不是删除",before["id"].toString());
        awaitCondition(studio,[&]{return db.get("jobs",jid)["stage"]=="execute";});
        require(db.get("jobs",jid)["reply"].toString().isEmpty(),"premature success before stale plan");
        // The visible Studio correctly disallows manual mutation while an
        // accepted edit is running. Model an independent process's valid
        // revisioned write using the same native Edit + Store functions.
        auto concurrentWrite=[&](QString pid,QString target,double gain){
            auto d=current(pid);Edit::apply(d,"volume",{{"clipId",target},{"volume",gain}});
            d["revision"]=d["revision"].toInteger()+1;d["updatedAt"]=nowISO();db.saveDocument(d);
            return current(pid);
        };
        const auto beforeStale=concurrentWrite(before["id"].toString(),cid(before,0),.75);
        auto staleAtWrite=done(jid,"failed");
        require(staleAtWrite["reply"].toString().isEmpty()&&staleAtWrite["phase"]=="未修改"&&
            clip(beforeStale,cid(before,0))["volume"]==.75&&
            TypedIntent::fingerprint(current(before["id"].toString()))==TypedIntent::fingerprint(beforeStale),"stale-at-write claimed success or modified user work");
        // A receipt marker alone must not claim progress after the accepted
        // plan's durable current state diverged.
        before=fresh("partial current draft changed","local");
        jid=start("第2段静音，第3段裁成1.2秒，其他不动",before["id"].toString());
        awaitCondition(studio,[&]{auto job=db.get("jobs",jid);auto list=job["commands"].toArray();
            return !list.isEmpty()&&!db.get("typedIntentReceipts",jid+"/"+list.first().toObject()["stepId"].toString()).isEmpty();});
        const auto diverged=concurrentWrite(before["id"].toString(),cid(before,0),.7);
        studio.cancelJob(jid);const auto stoppedDiverged=done(jid,"cancelled");
        require(stoppedDiverged["phase"]=="写入待核对"&&stoppedDiverged["reply"].toString().isEmpty()&&
            clip(diverged,cid(before,0))["volume"]==.7&&TypedIntent::fingerprint(current(before["id"].toString()))==TypedIntent::fingerprint(diverged),
            "cancel falsely confirmed divergent stored receipts");
        // True partial typed edit: cancel after one actual durable step; retry
        // uses verified prefix and does not replay the committed first step.
        before=fresh("partial two steps","local");const auto multiID=before["id"].toString();
        jid=start("第2段静音，第3段裁成1.2秒，其他不动",multiID);
        awaitCondition(studio,[&]{auto job=db.get("jobs",jid);auto list=job["commands"].toArray();
            return !list.isEmpty()&&!db.get("typedIntentReceipts",jid+"/"+list.first().toObject()["stepId"].toString()).isEmpty();});
        studio.cancelJob(jid);const auto stopped=done(jid,"cancelled");const auto afterFirst=current(multiID);
        require(stopped["phase"]=="已保存 1 步"&&stopped["reply"].toString().isEmpty(),"verified partial cancel did not truthfully report its prefix");
        require(afterFirst["revision"].toInteger()==before["revision"].toInteger()+1&&clip(afterFirst,cid(before,1))["volume"]==0&&clip(afterFirst,cid(before,2))["durationMs"]==2000,"cancel did not preserve exact prefix");
        // Recreate Studio/Store from real SQLite at the paused boundary.
        {MediaEngine againMedia;Studio again(root,&againMedia);again.openProject(multiID);
         again.retryJob(jid);awaitCondition(again,[&]{return terminal(db.get("jobs",jid));});
         require(db.get("jobs",jid)["status"]=="completed","cold typed retry did not complete");}
        studio.openProject(multiID);
        auto resumed=db.get("jobs",jid);requireReceipt(db,resumed,2);
        auto multi=current(multiID);require(multi["revision"].toInteger()==before["revision"].toInteger()+2&&clip(multi,cid(before,2))["durationMs"]==1200,"retry duplicate or missing step");
        // Human edits between finished assistant turns survive the next turn.
        studio.perform("volume",{{"clipId",cid(before,0)},{"volume",.7}});
        auto human=current(multiID);auto nextLocal=local("第3段裁成1.0秒，但第2段不动",human);requireReceipt(db,nextLocal,1);
        ensureOther(human,current(multiID),{cid(before,2)});studio.undo();
        require(current(multiID)["clips"]==human["clips"],"undo crossed manual edit");studio.redo();

        std::cerr<<"cold partial retry and follow-up verified\n";
        // A queued request is bound to its actual send-time snapshot. It may
        // not widen or change target because an earlier remote job finishes.
        before=fresh("queued prompt revision","typed-loopback");const auto queuedPid=before["id"].toString();
        jid=pending("把第2个视频音量调到50%，不是删除",before);
        const auto beforeQueue=jobIds(db);const auto queuedPrompt=QStringLiteral("第3段裁成1.2秒，但第2段不动");
        require(studio.send(queuedPrompt),studio.error());const auto priorCalls=ep.models.size();
        sendResponse(acceptedPayload());done(jid,"completed");
        QString queued;awaitCondition(studio,[&]{queued=qid(db,queuedPid,queuedPrompt,beforeQueue);return !queued.isEmpty()&&terminal(db.get("jobs",queued));});
        done(queued,"failed");require(ep.models.size()==priorCalls&&clip(current(queuedPid),cid(before,2))["durationMs"]==2000,"queued stale snapshot applied");

        // While A plans, manual B can change safely without stealing A's
        // target. Current visible project remains B after A completes.
        auto A=fresh("project A","typed-loopback"),B=fresh("project B","typed-loopback");
        const auto aid=A["id"].toString(),bid=B["id"].toString();
        studio.openProject(aid);studio.setActiveConnectionId("typed-loopback");
        jid=pending("把第2个视频音量调到50%，不是删除",A);
        studio.openProject(bid);studio.perform("volume",{{"clipId",cid(B,0)},{"volume",.8}});const auto afterB=current(bid);
        sendResponse(acceptedPayload());done(jid,"completed");
        require(clip(current(aid),cid(A,1))["volume"]==.5&&TypedIntent::fingerprint(current(bid))==TypedIntent::fingerprint(afterB)&&studio.project()["id"]==bid,"cross-project targeting");
        // Cancel in flight, manually modify same project, explicit retry of
        // the stale original guard stays blocked. No unsafe auto-replan.
        before=fresh("late provider after manual change","typed-loopback");jid=pending("把第2个视频音量调到50%，不是删除",before);
        studio.cancelJob(jid);done(jid,"cancelled");
        studio.perform("volume",{{"clipId",cid(before,0)},{"volume",.35}});auto latest=current(before["id"].toString());
        if(ep.pending)sendResponse(acceptedPayload());
        for(int i=0;i<5;++i){QCoreApplication::processEvents(QEventLoop::AllEvents,10);QThread::msleep(10);}
        studio.retryJob(jid);require(!studio.error().isEmpty(),"stale retry should be rejected");studio.clearError();
        require(TypedIntent::fingerprint(current(before["id"].toString()))==TypedIntent::fingerprint(latest),"stale retry changed manual edit");

        std::cerr<<"queued stale, project isolation, manual stale verified\n";
        // Read-only legacy pathway remains without write. The typed gate
        // never converts consultation or the text quotation into directives.
        before=fresh("read-only legacy","local");jid=start("怎么删除第三个视频？",before["id"].toString());
        awaitCondition(studio,[&]{return terminal(db.get("jobs",jid));});
        require(!db.get("jobs",jid).contains("typedIntentKey")&&TypedIntent::fingerprint(current(before["id"].toString()))==TypedIntent::fingerprint(before),"query turned into mutation");

        std::cerr<<"read-only verified\n";
        // Actual native export after typed edit, via Studio.exportTo as an
        // explicit second user action. These are not typed export tickets.
        auto outDir=qEnvironmentVariable("ANTCUT_TYPED_OUTPUT_DIR");
        if(outDir.isEmpty())outDir=scratch.filePath("outputs");
        QDir().mkpath(outDir);QDir out(outDir);
        // Diagnostic replays opt in explicitly. Normal native tests retain
        // the same export path, original deadlines and A/V/receipt assertions.
        const bool traceExports=qEnvironmentVariableIntValue("ANTCUT_NATIVE_EXPORT_TRACE")==1;
        // The existing explicit synthetic output directory also retains the
        // raw sanitized trace if an outer runner must terminate a stuck
        // process before this catch block. Never overwrite a previous trace.
        const QDir traceDir(out.filePath("native-export-trace-"+QUuid::createUuid().toString(QUuid::Id128)));
        std::unique_ptr<Diagnostics::Session> traceSession;
        if(traceExports)traceSession=std::make_unique<Diagnostics::Session>(traceDir.path());
        QSet<QString> consumedTraces;
        int exportOrdinal=0;
        // Retain selected actual phase records before the temporary native
        // project and diagnostic session are destroyed, even on timeout.
        auto phasesForExport=[&](int ordinal,const QString &project){
            QJsonArray phases;
            QString traceId;
            for(const auto &file:traceDir.entryList({"*.log"},QDir::Files)){
                QFile log(traceDir.filePath(file));
                if(!log.open(QIODevice::ReadOnly)) continue;
                while(!log.atEnd()){
                    const auto row=QJsonDocument::fromJson(log.readLine()).object();
                    if(row.value("event")!="export.native_phase")continue;
                    const auto data=row.value("data").toObject();
                    const auto candidate=data.value("traceId").toString();
                    if(data.value("phase")=="entered"&&data.value("projectId")==project&&
                        !candidate.isEmpty()&&!consumedTraces.contains(candidate)){
                        traceId=candidate;
                    }
                    if(candidate.isEmpty()||candidate!=traceId)continue;
                    phases.append(data);
                }
            }
            if(!traceId.isEmpty())consumedTraces.insert(traceId);
            const auto text=QJsonDocument(QJsonObject{{"ordinal",ordinal},{"nativeTrace",phases}}).toJson(QJsonDocument::Compact);
            std::cerr<<"TYPED_EXPORT_PHASES "<<text.constData()<<"\n";
            return phases;
        };
        auto exportDraft=[&](QString path){
            require(!QFileInfo::exists(path),"avoid overwrite");
            auto checkComplete=[&]{
                awaitCondition(studio,[&]{return QFileInfo(path).size()>0&&!media.exporting();});
                require(MediaEngine::probe(path)["durationMs"].toInteger()>=7900,"real export too short");
                const auto records=db.list("exports");bool completed=false;
                for(auto v:records){const auto r=v.toObject();if(r["status"]=="completed"&&r["path"].toString()==path)completed=true;}
                require(completed,"not a committed export");
            };
            if(!traceExports){
                studio.exportTo(QUrl::fromLocalFile(path));
                checkComplete();
                return;
            }
            const auto ordinal=++exportOrdinal;
            const auto exportProject=studio.project().value("id").toString();
            QElapsedTimer clock;clock.start();
            qint64 lastBeat=0,maxBeatGap=0,beatCount=0,dispatchMs=-1;
            QTimer heartbeat;heartbeat.setInterval(100);
            if(traceExports){
                QObject::connect(&heartbeat,&QTimer::timeout,&heartbeat,[&]{
                    const auto elapsed=clock.elapsed();maxBeatGap=qMax(maxBeatGap,elapsed-lastBeat);
                    lastBeat=elapsed;++beatCount;
                });
                heartbeat.start();
            }
            auto retain=[&](bool passed){
                if(!traceExports)return QJsonArray{};
                heartbeat.stop();
                const auto elapsed=clock.elapsed();
                const auto marker=db.get("app","manualExport");
                const auto id=marker.value("id").toString();
                const auto actual=id.isEmpty()?QJsonObject{}:db.get("exports",id);
                QJsonObject matchingExport;int matchingCount=0;
                for(const auto v:db.list("exports")){
                    const auto row=v.toObject();
                    if(row.value("path")==path){matchingExport=row;++matchingCount;}
                }
                const auto facts=QJsonDocument(QJsonObject{{"ordinal",ordinal},{"checksPassed",passed},
                    {"elapsedMs",elapsed},{"dispatchMs",dispatchMs},{"heartbeatCount",beatCount},
                    {"maxHeartbeatGapMs",qMax(maxBeatGap,elapsed-lastBeat)},{"nativeActive",media.exporting()},
                    {"nativeProgress",media.exportProgress()},{"destinationPresent",QFileInfo(path).isFile()},
                    {"destinationBytes",QFileInfo(path).size()},{"manualExportMarkerPresent",!id.isEmpty()},
                    {"manualExportStatus",actual.value("status")},{"matchingExportCount",matchingCount},
                    {"matchingExportStatus",matchingExport.value("status")},
                    {"studioErrorCode",studio.error().isEmpty()?QString{}:Diagnostics::errorCode(studio.error())}
                }).toJson(QJsonDocument::Compact);
                std::cerr<<"TYPED_EXPORT_WAIT "<<facts.constData()<<"\n";
                return phasesForExport(ordinal,exportProject);
            };
            try{
                studio.exportTo(QUrl::fromLocalFile(path));
                dispatchMs=clock.elapsed();
                checkComplete();
            }catch(...){
                // Failure observation must never replace the original exception.
                try{retain(false);}catch(...){}
                throw;
            }
            if(traceExports){
                const auto phases=retain(true);
#ifdef Q_OS_MACOS
                QStringList actualOrder;
                for(const auto phase:phases)actualOrder.append(phase.toObject().value("phase").toString());
                // These are causally ordered boundaries. queue_return and
                // gui samples can interleave with the callback and are NOT
                // ordered against delivery by this oracle.
                const QStringList requiredOrder{"entered","build_enter","build_return","session_create_enter",
                    "session_ready","dispatch_enter","callback_enter","publish_enter","publish_return",
                    "queue_enter","gui_delivery","gui_changed_return","gui_finished_return"};
                int previous=-1;
                for(const auto &phase:requiredOrder){
                    const int found=actualOrder.indexOf(phase,previous+1);
                    require(found>previous,"native export trace missing causal phase: "+phase);
                    previous=found;
                }
#endif
            }
        };
        before=fresh("mute actual export","local");
        const auto mpid=before["id"].toString();local("不要去掉视频的画面，只让第2段无声",before);
        const auto mutedFile=out.filePath("typed-muted.mp4");exportDraft(mutedFile);
        require(audioRms(mutedFile,.4,1)>.02&&audioRms(mutedFile,2.4,1)<.005&&audioRms(mutedFile,4.3,1)>.02,"actual audio mute/preservation failed");
        // Match native output's second picture against source referenced by
        // actual asset ID, not assumed ordering of asynchronous imports.
        const auto targetAsset=clipAt(before,1)["assetId"].toString();const auto idx=indexOfId(before["assets"].toArray(),targetAsset);
        require(idx>=0&&frameError(frame(mutedFile,2.5),frame(before["assets"].toArray()[idx].toObject()["path"].toString(),.5))<12,"muting changed actual picture");
        // Explicit user-supplied factual text in a real timed caption. Full
        // existing footage/volume remains protected; no ASR truth inference.
        studio.perform("subtitle",{{"text","实际售价 28 元"},{"startMs",500},{"durationMs",1200}});
        const auto captionBefore=current(mpid);const auto captionId=captionBefore["clips"].toArray().last().toObject()["id"].toString();
        const auto exactCaptionPrompt=QStringLiteral("把第1条字幕改为「实际售价 23 元」，只改文字，其他不动");
        studio.setActiveConnectionId("typed-loopback");
        jid=pending(exactCaptionPrompt,captionBefore);auto wrong=acceptedPayload();
        auto wrongCmd=wrong["commands"].toArray().first().toObject();wrongCmd["text"]="实际售价 39 元";
        wrong["commands"]=QJsonArray{wrongCmd};sendResponse(wrong);done(jid,"failed");
        require(TypedIntent::fingerprint(current(mpid))==TypedIntent::fingerprint(captionBefore),"unverified price overwrote protected fact");
        studio.setActiveConnectionId("local");
        local(exactCaptionPrompt,captionBefore);
        auto captioned=current(mpid);ensureOther(captionBefore,captioned,{captionId});
        require(clip(captioned,captionId)["text"]=="实际售价 23 元"&&clip(captioned,captionId)["startMs"]==500,"caption fact/time mismatch");
        const auto captionFile=out.filePath("typed-captioned.mp4");exportDraft(captionFile);
        require(audioRms(captionFile,2.4,1)<.005&&audioRms(captionFile,4.3,1)>.02,"caption edit changed original sound");
        require(frameError(frame(mutedFile,.9,160,90),frame(captionFile,.9,160,90))>.1&&
            frameError(frame(mutedFile,2.5,160,90),frame(captionFile,2.5,160,90))<5,"actual caption pixels missing or unrelated picture changed");
        {MediaEngine second;Studio reopened(root,&second);reopened.openProject(mpid);
         require(QJsonArray::fromVariantList(reopened.timelineClips())==captioned["clips"].toArray(),"actual cold reopen mismatch");
         reopened.undo();require(clip(current(mpid),captionId)["text"]=="实际售价 28 元","undo lost manual caption");
         reopened.redo();require(clip(current(mpid),captionId)["text"]=="实际售价 23 元","redo failed");}
        // Real automatically timed native caption must keep its current
        // in/out on explicit text-only requests, even when new text is longer.
        auto pinned=fresh("native automatic caption pinned");const auto pinnedPid=pinned["id"].toString();
        require(studio.addCaption("短句",500),"actual native automatic caption creation failed");
        pinned=current(pinnedPid);QString autoId;QJsonObject autoCaption;
        for(auto v:pinned["clips"].toArray())if(v.toObject()["track"]=="subtitle"){autoCaption=v.toObject();autoId=autoCaption["id"].toString();}
        require(!autoId.isEmpty()&&autoCaption["autoReadingMs"]==autoCaption["durationMs"],"missing native auto reading marker");
        const auto pinPrompt=QStringLiteral("把第一行字幕变成「这是比原来更长的字幕文字」，开始和结束时刻保持");
        auto pinnedJob=local(pinPrompt,pinned);requireReceipt(db,pinnedJob,1);
        const auto pinnedAfter=current(pinnedPid),pinnedRow=clip(pinnedAfter,autoId);
        ensureOther(pinned,pinnedAfter,{autoId});
        require(pinnedRow["text"]=="这是比原来更长的字幕文字"&&pinnedRow["startMs"]==autoCaption["startMs"]&&pinnedRow["durationMs"]==autoCaption["durationMs"]&&
            !pinnedRow.contains("autoReadingMs"),"actual native caption timing was recalculated");
        auto pinnedNoop=local(pinPrompt,pinnedAfter);
        require(pinnedNoop["typedAlreadySatisfied"].toBool()&&TypedIntent::fingerprint(current(pinnedPid))==TypedIntent::fingerprint(pinnedAfter),"literal caption no-op mutated");
        auto fadeBefore=fresh("visual fade actual export");const auto fadePid=fadeBefore["id"].toString(),fadeTarget=cid(fadeBefore,1);
        const auto noFadeFile=out.filePath("typed-before-fade.mp4");exportDraft(noFadeFile);
        auto fadeJob=local("第2段视频淡入1秒，淡出0.5秒",fadeBefore);
        requireReceipt(db,fadeJob,1);auto fadeAfter=current(fadePid);ensureOther(fadeBefore,fadeAfter,{fadeTarget});
        auto faded=clip(fadeAfter,fadeTarget);
        require(faded["fadeInMs"]==1000&&faded["fadeOutMs"]==500&&faded["audioFadeInMs"]==0&&faded["audioFadeOutMs"]==0,"visual fade changed original audio envelope");
        const auto fadeFile=out.filePath("typed-visual-fade.mp4");exportDraft(fadeFile);
        require(frameError(frame(noFadeFile,2.2),frame(fadeFile,2.2))>10&&
                frameError(frame(noFadeFile,3.2),frame(fadeFile,3.2))<4&&
                frameError(frame(noFadeFile,3.8),frame(fadeFile,3.8))>6&&
                frameError(frame(noFadeFile,4.2),frame(fadeFile,4.2))<4,"visual fade rendered wrong region");
        for(double at:{2.12,2.5,3.2,3.75}){
            const auto beforeRms=audioRms(noFadeFile,at,.12),afterRms=audioRms(fadeFile,at,.12);
            require(beforeRms>.01&&std::abs(beforeRms-afterRms)<.01,"visual fade changed audible audio envelope");
        }
        studio.undo();require(current(fadePid)["clips"]==fadeBefore["clips"],"fade undo corrupted draft");studio.redo();
        require(current(fadePid)["clips"]==fadeAfter["clips"],"fade redo corrupted draft");
        fadeBefore=current(fadePid);local("第2段视频淡入0.8秒",fadeBefore);
        faded=clip(current(fadePid),fadeTarget);
        require(faded["fadeInMs"]==800&&faded["fadeOutMs"]==500,"single fade did not preserve other edge");
        fadeBefore=current(fadePid);
        local("第2段视频淡入1.8秒，淡出1秒",fadeBefore,"failed");
        require(TypedIntent::fingerprint(current(fadePid))==TypedIntent::fingerprint(fadeBefore),"out of range fade wrote draft");
        ++composed;
        std::cerr<<"actual paired visual fade and original audio preserved\n";
        for(int i=0;i<sourcePaths.size();++i)require(hashFile(sourcePaths[i])==sourceHashes[i],"original source changed");
        auto freezeTiming=[&](const QJsonObject&d){
            QList<double> values;for(int i=0;i<20;++i){
                QElapsedTimer timer;timer.start();auto b=TypedIntent::freeze("把第2个视频音量调到50%，不是删除",d,newId(),QJsonArray{},0);
                values.append(timer.nsecsElapsed()/1000000.0);
                require(b["state"]=="bound","timing fixture did not bind");
            }
            std::sort(values.begin(),values.end());
            return QJsonObject{{"clips",d["clips"].toArray().size()},{"samples",values.size()},{"median_ms",values[values.size()/2]},{"p95_ms",values[18]},{"max_ms",values.last()}};
        };
        auto largeFixture=fixture;QJsonArray many;
        for(int i=0;i<256;++i){auto c=clipAt(fixture,i%4);c["id"]=QString("timing-clip-%1").arg(i);c["startMs"]=i*2000;many.append(c);}
        largeFixture["clips"]=many;
        const auto compactTiming=freezeTiming(fixture),largeTiming=freezeTiming(largeFixture);
        for(int i=256;i<513;++i){auto c=clipAt(fixture,i%4);c["id"]=QString("timing-clip-%1").arg(i);c["startMs"]=i*2000;many.append(c);}
        largeFixture["clips"]=many;
        require(TypedIntent::freeze("把第2个视频音量调到50%，不是删除",largeFixture,newId(),{},0)["state"]=="clarify","oversized pilot route did not stop");
        const QList<QJsonObject> malformedTimes{
            {{"inMs",std::numeric_limits<qint64>::max()},{"durationMs",2000}},
            {{"inMs",std::numeric_limits<qint32>::max()-500},{"durationMs",2000}},
            {{"inMs",0},{"durationMs",std::numeric_limits<qint64>::max()}},
            {{"inMs",-1},{"durationMs",2000}},
            {{"inMs",0},{"durationMs",-1}},
            {{"inMs",0.5},{"durationMs",2000}},
            {{"inMs","1000"},{"durationMs",2000}},
        };
        for(const auto &times:malformedTimes){
            auto broken=fixture;auto rows=broken["clips"].toArray();auto c=rows.at(1).toObject();
            for(auto it=times.begin();it!=times.end();++it)c[it.key()]=it.value();
            rows[1]=c;broken["clips"]=rows;
            const auto result=TypedIntent::freeze("把第2段视频前1秒移除",broken,newId(),{},0);
            require(result["state"]=="clarify"&&!result.contains("guard")&&!result.contains("intent"),
                "legacy malformed timing authorized a write");
            require(result["reason"]=="片段时间需核实"||result["reason"]=="片段时间超出范围",
                "legacy malformed timing was not rejected before arithmetic");
        }
        QJsonObject result{{"actual_auto_caption_pinned",true},{"composed_probes",composedProbe},{"composed_actual",composed},{"reference_clarifications",referenceClarity},{"history_two_followups",true},{"visual_fade_native_exports",2},{"accept_cancel_no_early_success",true},{"accept_stale_no_early_success",true},{"cancel_divergent_receipt_uncertain",true},{"malformed_legacy_timing_clarified",malformedTimes.size()},{"oversized_scope_clarified",true},{"freeze_latency_exploratory",QJsonArray{compactTiming,largeTiming}},{"unique_named_target",true},{"complex_native",complex},{"clarification",clarified},{"provider_accepted",acceptedRemote},{"provider_rejected",rejectedRemote},
            {"no_extra_provider_requests",true},{"raw_helper_envelope_forgery_rejected",true},{"actual_raw_failure_reasons",rawFailures},{"minimal_provider_projection",true},{"atomic_receipts",true},{"partial_cancel_retry",true},{"manual_stale_retry_rejected",true},
            {"queued_snapshot_stale",true},{"same_revision_external_change_rejected",true},{"external_media_replacement_rejected",true},{"cross_project",true},{"query_no_write",true},{"already_satisfied",true},{"legacy_marker_blocked",true},
            {"source_hashes_unchanged",sourcePaths.size()},{"actual_user_exports",2},{"mute_audio",true},{"mute_preserves_picture",true},
            {"explicit_caption_fact_preserved_timing_sound",true},{"wrong_price_provider_rejected",true},{"cold_reopen_undo_redo",true},
            {"cold_resume_across_studio",true},{"events",events}};
        if(qEnvironmentVariable("ANTCUT_TYPED_LONG_BENCH")=="1"){
            QJsonArray longResults;
            for(int captions:{2000,10000}){
                auto longDoc=fixture;
                auto rows=longDoc["clips"].toArray();
                for(int i=0;i<captions;++i)rows.append(QJsonObject{{"id",QString("long-caption-%1").arg(i)},{"track","subtitle"},{"assetId",""},
                    {"startMs",10000+i*100},{"durationMs",100},{"inMs",0},{"text","人工保留字幕"}});
                longDoc["clips"]=rows;
                auto longBefore=fresh(QString("large typed gate %1").arg(captions),"local",longDoc);const auto pid=longBefore["id"].toString();
                const auto originalHash=TypedIntent::fingerprint(longBefore);
                QList<double> sendWall,eventDelay,terminalTimes;
                for(int repeat=0;repeat<10;++repeat){
                    const auto prior=jobIds(db);const auto p=QStringLiteral("把第2段视频前1秒移除");
                    QElapsedTimer timer;timer.start();double eventMs=-1;
                    QTimer::singleShot(0,&app,[&]{eventMs=timer.nsecsElapsed()/1000000.0;});
                    require(studio.send(p),"large pilot request not accepted");
                    sendWall.append(timer.nsecsElapsed()/1000000.0);
                    QString job;awaitCondition(studio,[&]{job=qid(db,pid,p,prior);return eventMs>=0&&!job.isEmpty()&&terminal(db.get("jobs",job));});
                    eventDelay.append(eventMs);terminalTimes.append(timer.nsecsElapsed()/1000000.0);
                    require(db.get("jobs",job)["status"]=="failed"&&TypedIntent::fingerprint(current(pid))==originalHash,"large scope mutated or falsely completed");
                }
                auto stats=[](QList<double> a){std::sort(a.begin(),a.end());return QJsonObject{{"median_ms",(a[4]+a[5])/2},{"p95_ms",a.last()},{"max_ms",a.last()}};};
                longResults.append(QJsonObject{{"caption_count",captions},{"samples",10},{"send_wall",stats(sendWall)},
                    {"next_event",stats(eventDelay)},{"terminal_time",stats(terminalTimes)},{"clarified_no_write",true}});
            }
            result["large_scope_actual_send_exploratory"]=longResults;
        }
        const auto sessionStats=TypedIntentSession::statistics();
        if(TypedIntentSession::enabled()){
            require(sessionStats["prepared"].toInteger()>0&&sessionStats["reused"].toInteger()>0&&
                sessionStats["requested"].toInteger()>sessionStats["prepared"].toInteger()&&
                sessionStats["live"].toInteger()==0,"accepted typed session pilot not exercised or leaked");
        }else require(sessionStats["prepared"]==0&&sessionStats["requested"]==0&&sessionStats["live"]==0,
            "disabled session pilot used cache");
        result["acceptedSessionPilot"]=TypedIntentSession::enabled();
        result["acceptedSessionStats"]=sessionStats;
        QFile report(out.filePath("typed-studio-report.json"));require(report.open(QIODevice::NewOnly|QIODevice::WriteOnly),"report exists");report.write(QJsonDocument(result).toJson());
        std::cout<<js(result).toStdString()<<"\n";return 0;
    }catch(const std::exception &e){std::cerr<<e.what()<<"\n";return 1;}
}
