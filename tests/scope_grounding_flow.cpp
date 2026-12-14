// Actual independently authored typed provider proposals on loopback.
// The deterministic fixture plans here test the host contract, not model quality.
#define main previous_chat_routing_main
#include "chat_routing.cpp"
#undef main
#include "typedintent.h"
#include "scopeevidence.h"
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
}
// Independently authored exact operation and reference acceptance. This
// fixture does not derive its expectations from the candidate Guard or model.
int main(int argc,char**argv){
    QGuiApplication app(argc,argv);app.setQuitOnLastWindowClosed(false);
    try{
        const bool directOnly=argc>1&&QString::fromUtf8(argv[1])=="--direct-only";
        QTemporaryDir scratch;require(scratch.isValid(),"scratch unavailable");
        QStringList paths;
#ifdef Q_OS_WIN
        constexpr auto encoder="libopenh264";
#else
        constexpr auto encoder="libx264";
#endif
        for(int i=0;i<3;++i){
            auto p=scratch.filePath(QString("video-%1.mp4").arg(i));
            require(QProcess::execute("ffmpeg",{"-nostdin","-v","error","-f","lavfi","-i",QString("color=%1:s=160x90:r=25:d=4").arg(QStringList{"red","blue","green"}.at(i)),
                "-f","lavfi","-i",QString("sine=frequency=%1:sample_rate=48000:duration=4").arg(240+200*i),
                "-c:v",encoder,"-pix_fmt","yuv420p","-c:a","aac","-t","4",p})==0,"fixture video");paths.append(p);
        }
        const auto audioPath=scratch.filePath("score.wav");
        require(QProcess::execute("ffmpeg",{"-nostdin","-v","error","-f","lavfi","-i","sine=frequency=700:sample_rate=48000:duration=4","-c:a","pcm_s16le",audioPath})==0,"score fixture");
        paths.append(audioPath);
        const auto root=scratch.filePath("studio");QDir().mkpath(root);
        MediaEngine media;Studio studio(root,&media);Store db(root);Endpoint ep;
        require(studio.saveConnection({{"id","scope-loopback"},{"name","scope fixture"},{"kind","api"},{"model","model-alpha"},{"vision",false},{"endpoint",ep.url()}}),studio.error());
        studio.newProject("scope fixture originals");
        QVariantList urls;for(auto p:paths)urls.append(QUrl::fromLocalFile(p));studio.importUrls(urls);
        awaitCondition(studio,[&]{return studio.timelineClips().size()==4;});
        const auto original=studio.project()["id"].toString();
        auto fixture=db.get("documents",original);const auto originalHash=TypedIntent::fingerprint(fixture);
        QJsonArray rows;QStringList vIds,mIds;QJsonObject baseAudio;
        int v=0;
        for(auto val:fixture["clips"].toArray()){
            auto row=val.toObject();
            if(row["track"]=="video"){
                row["startMs"]=4000*v++;row["inMs"]=0;row["durationMs"]=4000;row["fadeInMs"]=0;row["fadeOutMs"]=0;
                row["audioFadeInMs"]=100;row["audioFadeOutMs"]=200;row["volume"]=1;
                vIds<<row["id"].toString();rows.append(row);
            }else if(row["track"]=="audio")baseAudio=row;
        }
        require(vIds.size()==3&&!baseAudio.isEmpty(),"import topology");
        for(int i=0;i<3;++i){
            auto a=baseAudio;a["id"]=newId();a["startMs"]=i*4000;a["durationMs"]=4000;a["inMs"]=0;a["volume"]=1;
            a["libraryAudioKind"]=i==0?"effect":"music";mIds<<a["id"].toString();rows.append(a);
        }
        auto caption=QJsonObject{{"id",newId()},{"track","subtitle"},{"assetId",""},{"startMs",500},{"inMs",0},{"durationMs",1600},
            {"text","今日售价 28 元（会员）"},{"userFacts",QJsonObject{{"manual",true},{"priceNote",QJsonValue::Null}}}};
        const auto capId=caption["id"].toString();rows.append(caption);fixture["clips"]=rows;
        fixture["width"]=160;fixture["height"]=90;fixture["fps"]=25;fixture["fpsAutomatic"]=false;fixture["formatManual"]=true;
        const auto current=[&](const QString&id){return db.get("documents",id);};
        auto fresh=[&](const QString&label,const QString&route=QStringLiteral("scope-loopback"),QJsonObject setup=QJsonObject{}){
            auto d=setup.isEmpty()?fixture:setup;d["id"]=newId();d["name"]=label;d["revision"]=0;db.saveDocument(d);
            studio.openProject(d["id"].toString());studio.setActiveConnectionId(route);studio.setSelectedClipId(vIds[0]);return current(d["id"].toString());
        };
        auto volume=[&](QString id,double gain){return QJsonObject{{"op","volume"},{"clip_id",id},{"gain",gain}};};
        auto fade=[&](QString id,int in,int out){return QJsonObject{{"op","fade"},{"clip_id",id},{"fade_in_ms",in},{"fade_out_ms",out}};};
        auto trim=[&](QString id,int in,int len){return QJsonObject{{"op","trim"},{"clip_id",id},{"in_ms",in},{"duration_ms",len}};};
        auto textOp=[&](QString id,QString text){return QJsonObject{{"op","caption_text"},{"clip_id",id},{"text",text}};};
        auto condition=[&](QString id,QJsonObject f){return QJsonObject{{"kind","clip_fields"},{"clip_id",id},{"fields",f}};};
        struct Probe{QString label,prompt;QJsonObject op,fields;};
        const QList<Probe> cases{
            {"audio-ordinal","请把第2条音频音量调到30%，其他都不动",volume(mIds[1],.3),{{"volume",.3}}},
            {"music-role","把第2条音乐的音量设置为百分之二十五，原声不变",volume(mIds[2],.25),{{"volume",.25}}},
            {"music-mute","给我把第一段背景音乐静音，原声保持不变",volume(mIds[1],0),{{"volume",0}}},
            {"visual-fade","给第二段镜头的画面加0.7秒淡入和0.4秒淡出，原声不变",fade(vIds[1],700,400),{{"fadeInMs",700},{"fadeOutMs",400},{"audioFadeInMs",100},{"audioFadeOutMs",200}}},
            {"fade-paired","把第3段视频设置淡入为0.5秒，淡出0.8秒",fade(vIds[2],500,800),{{"fadeInMs",500},{"fadeOutMs",800},{"audioFadeInMs",100},{"audioFadeOutMs",200}}},
            {"fade-one","给第2个镜头设置淡入0.3秒，背景音乐不动",fade(vIds[1],300,0),{{"fadeInMs",300},{"fadeOutMs",0},{"audioFadeInMs",100},{"audioFadeOutMs",200}}},
            {"partial-price","请把第一条字幕里的售价28改成35，只改文字，时长保持不变",textOp(capId,"今日售价 35 元（会员）"),{{"text","今日售价 35 元（会员）"},{"startMs",500},{"durationMs",1600}}},
            {"partial-number","把第1行文字里的数字28换成19，其他都不动",textOp(capId,"今日售价 19 元（会员）"),{{"text","今日售价 19 元（会员）"},{"startMs",500},{"durationMs",1600}}},
            {"spoken-percentage","把第2段视频的原声音量降低到百分之二十，画面保持不变",volume(vIds[1],.2),{{"volume",.2}}},
            {"whole-caption","把第1条字幕改成「这是新文字」，只改文字",textOp(capId,"这是新文字"),{{"text","这是新文字"},{"startMs",500},{"durationMs",1600}}},
            {"first-frame","只保留首段视频前1.3秒，其他都不动",trim(vIds[0],0,1300),{{"inMs",0},{"durationMs",1300}}}
        };
        int exact=0;
        for(const auto &c:cases){
            const auto basis=TypedIntent::freeze(c.prompt,fixture,newId(),{},0,{},true);
            const auto cmds=basis["intent"].toObject()["commands"].toArray();
            const bool ok=basis["state"]=="proposal"&&cmds==QJsonArray{c.op};
            std::cerr<<"DIRECT "<<c.label.toStdString()<<" "<<(ok?"EXACT":"NOT_BOUND")<<" "<<js(QJsonObject{{"state",basis["state"]},{"reason",basis["reason"]},{"commands",cmds}}).toStdString()<<"\n";
            exact+=ok;
        }
        std::cerr<<"DIRECT SUMMARY "<<exact<<"/"<<cases.size()<<"\n";
        if(directOnly)return 0;
        require(exact==cases.size(),"exact positive not grounded");
        auto alterRow=[](QJsonObject doc,const QString&id,const std::function<void(QJsonObject&)>&fn){
            auto rows=doc["clips"].toArray();for(qsizetype i=0;i<rows.size();++i){auto row=rows.at(i).toObject();
                if(row["id"]==id){fn(row);rows.replace(i,row);break;}}
            doc["clips"]=rows;return doc;
        };
        // Proof must not treat a numeric substring, duplicate number, music
        // role guess, selected/explicit conflict or negative predicate as authority.
        auto reject=[&](QString label,QString prompt,QJsonObject doc,QJsonArray selected={}){
            const auto b=TypedIntent::freeze(prompt,doc,newId(),selected,0,{},true);
            require(b["state"]!="proposal"&&b["state"]!="bound","negative bound: "+label+" "+js(b["intent"].toObject()));
            std::cerr<<"NO AUTHORITY "<<label.toStdString()<<"\n";
        };
        reject("duplicate-price",cases[6].prompt,alterRow(fixture,capId,[](QJsonObject&r){r["text"]="价格28，会员28";}));
        reject("embedded-price",cases[6].prompt,alterRow(fixture,capId,[](QJsonObject&r){r["text"]="原价128元";}));
        reject("unknown-music-role",cases[1].prompt,alterRow(fixture,mIds[0],[](QJsonObject&r){r.remove("libraryAudioKind");}));
        reject("protected-music","把第2条音乐静音，背景音乐不动",fixture);
        reject("protected-original","把第2段视频的原声静音，但原声不变",fixture);
        reject("only-text-conflict","把第2段视频的原声静音，只改文字",fixture);
        reject("selection-contradiction","选中的第二个视频静音",fixture,QJsonArray{vIds[2]});
        reject("forbidden-price","把第一条字幕里的售价28改成35，价格不要改成35",fixture);
        reject("negative-fade","不要给第二段镜头淡入0.7秒",fixture);
        auto onlyScore=fixture;QJsonArray scoreRows;
        for(auto val:fixture["clips"].toArray()){auto row=val.toObject();if(row["track"]=="audio"){
                if(row["id"]!=mIds[1])continue;row.remove("libraryAudioKind");}
            scoreRows.append(row);}
        onlyScore["clips"]=scoreRows;
        // Earlier behavior called a sole unknown-role audio "music".
        // The current explicit user safety requirement rejects that role
        // guess while retaining unambiguous actual audio-object authority.
        const auto oldGuess=TypedIntent::freeze("把独立伴奏的音量设为20%，原声不变",onlyScore,newId(),{},0,{},true);
        require(oldGuess["state"]!="proposal"&&oldGuess["state"]!="bound","unknown sole role guessed as accompaniment");
        const auto sole=TypedIntent::freeze("把第一条音频的音量设为20%，原声不变",onlyScore,newId(),{},0,{},true);
        require(sole["state"]=="proposal"&&sole["intent"].toObject()["commands"].toArray()==QJsonArray{volume(mIds[1],.2)},"explicit sole independent audio not bound");
        const auto locator=ScopeEvidence::inspect(cases[1].prompt,true);
        require(locator.mentions.size()==1&&locator.mentions.first().musicOnly&&ScopeEvidence::resolve(fixture,locator.mentions.first())==mIds[2],"scope fallback music ordinal inconsistent");
        std::cerr<<"SOLE UNKNOWN ROLE rejected + EXPLICIT AUDIO + SHARED LOCATOR exact\n";
        auto start=[&](Studio&s,const QString&prompt,const QString&pid){
            auto prior=jobIds(db);require(s.send(prompt),s.error());QString jid;
            awaitCondition(s,[&]{jid=qid(db,pid,prompt,prior);return !jid.isEmpty();});return jid;
        };
        auto done=[&](Studio&s,const QString&jid){
            awaitCondition(s,[&]{const auto j=db.get("jobs",jid);return terminal(j)||j["status"]=="awaiting_confirmation";});
            return db.get("jobs",jid);
        };
        auto reply=[&](const QString&prompt,const QJsonObject&op,const QJsonObject&fields){
            const auto con=ep.lastPlan["typedIntentContract"].toObject();const auto id=op["clip_id"].toString();
            require(con["mode"]=="propose"&&!con.contains("intentSpec")&&!con.contains("guard"),"provider no-answer contract");
            QJsonObject intent{{"schema_version",1},{"binding",con["binding"]},{"kind","edit"},{"objective",prompt},{"target_ids",QJsonArray{id}},
                {"commands",QJsonArray{op}},{"postconditions",QJsonArray{condition(id,fields)}},{"export_ticket_id",QJsonValue::Null},{"clarification",QJsonValue::Null}};
            ep.answer(9,0,js(QJsonObject{{"reply","fixture proposes, no completion"},{"commands",QJsonArray{}},{"intentSpec",intent},
                {"intentEvidence",QJsonArray{QJsonObject{{"clip_id",id},{"op",op["op"]},{"user_text",prompt}}}}}));
        };
        auto remote=[&](const Probe&c,QJsonObject before,bool accept){
            const auto pid=before["id"].toString(),target=c.op["clip_id"].toString();
            const auto calls=ep.models.size();auto job=start(studio,c.prompt,pid);
            awaitCondition(studio,[&]{return ep.pending!=nullptr;});reply(c.prompt,c.op,c.fields);
            auto j=done(studio,job);auto after=current(pid);
            std::cerr<<"REMOTE "<<c.label.toStdString()<<" "<<j["status"].toString().toStdString()<<" "<<j["error"].toString().toStdString()<<"\n";
            require(ep.models.size()==calls+1,"duplicated API call");
            if(accept){
                require(j["status"]=="completed","explicit valid operation not auto-committed");
                requireReceipt(db,j,1);ensureOther(before,after,{target});
                require(after["revision"].toInteger()==before["revision"].toInteger()+1,"wrong commit count");
                auto actual=clip(after,target);for(auto it=c.fields.begin();it!=c.fields.end();++it)require(actual[it.key()]==it.value(),"actual target field wrong "+it.key());
                auto expected=clip(before,target);for(auto it=c.fields.begin();it!=c.fields.end();++it)expected[it.key()]=it.value();
                if(c.op["op"]=="trim"){
                    // Native legacy JSON format materializes default speed and
                    // its derived source length; fix the expected representation
                    // explicitly, never drop arbitrary target fields.
                    if(!expected.contains("speed"))expected["speed"]=QJsonValue::Null;
                    expected["sourceDurationMs"]=c.fields["durationMs"];
                }
                require(actual==expected,"unrelated target field changed "+js(expected)+" != "+js(actual));
                const auto b=db.get("typedIntentBases",j["typedIntentKey"].toString());
                require(b["referenceAnchor"].toObject()["version"]==2&&b["referenceAnchor"].toObject()["targetId"]==target,"receipt anchor missing");
            }else{
                require(j["status"]!="completed"&&after==before,"unapproved candidate wrote");
                if(j["status"]=="awaiting_confirmation")studio.discardPendingProposal(j["typedPendingProposalId"].toString());
            }
            require(TypedIntent::fingerprint(current(original))==originalHash,"unrelated original modified");
            return j;
        };
        // Use independent literals/expected field values, not the host plan.
        for(auto c:cases)remote(c,fresh(c.label),true);
        const auto unknown=remote(Probe{"sole-unknown-role", "把独立伴奏的音量设为20%，原声不变",volume(mIds[1],.2),{{"volume",.2}}},fresh("sole unknown audio","scope-loopback",onlyScore),false);
        require(unknown["status"]!="awaiting_confirmation","unknown soundtrack role was staged");
        remote(Probe{"sole-explicit-audio", "把第一条音频的音量设为20%，原声不变",volume(mIds[1],.2),{{"volume",.2}}},fresh("sole explicit audio","scope-loopback",onlyScore),true);
        auto known=alterRow(onlyScore,mIds[1],[](QJsonObject&r){r["libraryAudioKind"]="music";});
        remote(Probe{"sole-proven-music", "把独立伴奏的音量设为20%，原声不变",volume(mIds[1],.2),{{"volume",.2}}},fresh("sole proven score","scope-loopback",known),true);
        {
            auto before=fresh("wrong music candidate");
            auto bad=cases[1];bad.label="wrong-role";bad.op=volume(mIds[0],.25);
            remote(bad,before,false);
        }
        {
            auto before=fresh("fabricated caption");auto bad=cases[6];bad.label="invented-price";bad.op=textOp(capId,"今日售价 99 元（会员）");bad.fields["text"]="今日售价 99 元（会员）";
            remote(bad,before,false);
        }
        {
            auto before=fresh("negated action");auto bad=cases[0];bad.label="negation";bad.prompt="不要改第2条音频的音量，其他不动";remote(bad,before,false);
        }
        // Actual one-target receipt followed by unrelated manual edit, cold
        // reopen and new scoped owner command. No prior source/target guess.
        auto before=fresh("followup after user edit","local");auto pid=before["id"].toString();
        const auto first=done(studio,start(studio,"把第2段视频的原声音量调到60%",pid));require(first["status"]=="completed","first local");
        requireReceipt(db,first,1);
        const auto firstBasis=db.get("typedIntentBases",first["typedIntentKey"].toString());
        const auto step=first["commands"].toArray().first().toObject()["stepId"].toString();
        const auto receipt=db.get("typedIntentReceipts",first["id"].toString()+"/"+step);
        auto journal=QJsonObject{{"verified",QJsonArray{receipt}},{"legacy_applied",QJsonArray{}}};
        const auto committed=current(pid);
        require(TypedIntent::resolveVerifiedReferenceAnchor(first,firstBasis,journal,committed)==vIds[1],"committed receipt anchor");
        auto wrongProject=committed;wrongProject["id"]=newId();
        require(TypedIntent::resolveVerifiedReferenceAnchor(first,firstBasis,journal,wrongProject).isEmpty(),"cross-project reference");
        auto wrongReceipt=receipt;wrongReceipt["turn_id"]="different-turn";
        require(TypedIntent::resolveVerifiedReferenceAnchor(first,firstBasis,QJsonObject{{"verified",QJsonArray{wrongReceipt}},{"legacy_applied",QJsonArray{}}},committed).isEmpty(),"wrong receipt turn");
        require(TypedIntent::resolveVerifiedReferenceAnchor(first,firstBasis,QJsonObject{{"verified",QJsonArray{}},{"legacy_applied",QJsonArray{}}},committed).isEmpty(),"missing receipt");
        auto badAnchor=firstBasis;auto anchor=badAnchor["referenceAnchor"].toObject();anchor["sourceHash"]="fake";badAnchor["referenceAnchor"]=anchor;
        require(TypedIntent::resolveVerifiedReferenceAnchor(first,badAnchor,journal,committed).isEmpty(),"fake source proof");
        auto changedAsset=committed;auto changedAssets=changedAsset["assets"].toArray();for(qsizetype i=0;i<changedAssets.size();++i){
            auto a=changedAssets.at(i).toObject();if(a["id"]==clip(committed,vIds[1])["assetId"]){a["path"]=paths[2];changedAssets.replace(i,a);break;}}
        changedAsset["assets"]=changedAssets;
        require(TypedIntent::resolveVerifiedReferenceAnchor(first,firstBasis,journal,changedAsset).isEmpty(),"replacement source accepted");
        auto duplicated=committed;auto duplicateRows=duplicated["clips"].toArray();duplicateRows.append(clip(committed,vIds[1]));duplicated["clips"]=duplicateRows;
        require(TypedIntent::resolveVerifiedReferenceAnchor(first,firstBasis,journal,duplicated).isEmpty(),"duplicate stable id accepted");
        studio.perform("volume",{{"clipId",vIds[0]},{"volume",.8}});auto afterManual=current(pid);
        require(TypedIntent::resolveVerifiedReferenceAnchor(first,firstBasis,journal,afterManual)==vIds[1],"unrelated manual edit revoked row authority");
        require(clip(afterManual,vIds[0])["volume"]==.8,"actual manual edit missing");
        studio.goHome();studio.openProject(original);
        {
            MediaEngine coldMedia;Studio cold(root,&coldMedia);cold.openProject(pid);cold.setActiveConnectionId("local");
            cold.setSelectedClipId(vIds[2]);
            auto j=done(cold,start(cold,"把刚才那个视频的原声减半",pid));
            require(j["status"]=="completed","cold prior not resolved");requireReceipt(db,j,1);
            auto latest=current(pid);require(clip(latest,vIds[1])["volume"]==.3,"wrong target after cold reopen");
            ensureOther(afterManual,latest,{vIds[1]});cold.undoRound();require(current(pid)["clips"]==afterManual["clips"],"new turn undo lost manual changes");
            cold.redo();require(current(pid)["clips"]==latest["clips"],"new turn redo failed");
        }
        studio.openProject(pid);studio.setActiveConnectionId("local");
        studio.perform("volume",{{"clipId",vIds[1]},{"volume",.65}});
        auto changed=current(pid);auto j=done(studio,start(studio,"把刚才那个视频静音",pid));
        require(j["status"]!="completed"&&current(pid)==changed,"changed prior target edited");
        std::cerr<<"REFERENCE real manual+cold+new target receipt+undo/redo exact; changed target declined\n";
        auto another=fresh("cross-project-prior","local");const auto anotherPid=another["id"].toString();
        j=done(studio,start(studio,"把刚才那个视频静音",anotherPid));
        require(j["status"]!="completed"&&current(anotherPid)==another,"cross project previous target edited");
        // A provider sees just the newly verified stable ID, never the
        // old prompt, saved receipt, source path or entire conversation.
        auto projected=fresh("remote new turn after manual","local");const auto projectedPid=projected["id"].toString();
        j=done(studio,start(studio,"把第2段视频的原声音量调到60%",projectedPid));requireReceipt(db,j,1);
        studio.perform("volume",{{"clipId",vIds[0]},{"volume",.7}});
        studio.setActiveConnectionId("scope-loopback");projected=current(projectedPid);
        const auto projectionPrompt=QStringLiteral("把刚才那个视频的原声减半");
        auto projectionJob=start(studio,projectionPrompt,projectedPid);
        awaitCondition(studio,[&]{return ep.pending!=nullptr;});
        const auto projectionContract=ep.lastPlan["typedIntentContract"].toObject();
        require(projectionContract["verifiedReferenceTargetId"]==vIds[1]&&!projectionContract.contains("guard")&&
            !ep.lastPlan.contains("history")&&!ep.lastPlan.contains("conversation"),"prior projection missing or excessive");
        reply(projectionPrompt,volume(vIds[1],.3),{{"volume",.3}});
        const auto projectionResult=done(studio,projectionJob);
        require(projectionResult["status"]=="completed","projected fresh turn did not complete");
        requireReceipt(db,projectionResult,1);ensureOther(projected,current(projectedPid),{vIds[1]});
        require(clip(current(projectedPid),vIds[1])["volume"]==.3,"projected wrong old target");
        // A new successful owner edit changes the previous target to that
        // real receipt, not whichever older target the assistant recalls.
        auto latestRef=fresh("intervening target","local");const auto latestPid=latestRef["id"].toString();
        j=done(studio,start(studio,"把第2段视频的原声音量调到60%",latestPid));requireReceipt(db,j,1);
        j=done(studio,start(studio,"把第3段视频的原声音量调到80%",latestPid));requireReceipt(db,j,1);
        j=done(studio,start(studio,"把它静音",latestPid));requireReceipt(db,j,1);
        require(clip(current(latestPid),vIds[2])["volume"]==0&&clip(current(latestPid),vIds[1])["volume"]==.6,"intervening actual target wrong");
        // The dialog's user-confirmed path has a separate atomic receipt,
        // not a normal typed journal. Only a genuinely applied single target
        // becomes a usable new reference; un-applied/stale/discarded does not.
        const QString pendingPrompt="请把需要调整的某个片段音量稍微调低一点";
        auto offer=[&](const QJsonObject&b){
            auto jid=start(studio,pendingPrompt,b["id"].toString());
            awaitCondition(studio,[&]{return ep.pending!=nullptr;});
            reply(pendingPrompt,volume(vIds[1],.7),{{"volume",.7}});
            auto proposed=done(studio,jid);
            require(proposed["status"]=="awaiting_confirmation"&&current(b["id"].toString())==b,"genuine pending proposal not isolated "+js(proposed));
            return proposed;
        };
        auto discardedBase=fresh("discard no reference");
        auto discarded=offer(discardedBase);auto discardId=discarded["typedPendingProposalId"].toString();
        require(studio.discardPendingProposal(discardId),"discard proposal");
        studio.setActiveConnectionId("local");
        j=done(studio,start(studio,"把刚才那个视频静音",discardedBase["id"].toString()));
        require(j["status"]!="completed"&&current(discardedBase["id"].toString())==discardedBase,"discarded proposal became target");
        auto appliedBase=fresh("explicit confirmation reference");const auto appliedPid=appliedBase["id"].toString();
        const auto pendingJob=offer(appliedBase);const auto proposalId=pendingJob["typedPendingProposalId"].toString();
        require(studio.applyPendingProposal(proposalId),"actual user apply button");
        awaitCondition(studio,[&]{return terminal(db.get("jobs",pendingJob["id"].toString()));});
        auto appliedJob=db.get("jobs",pendingJob["id"].toString());auto appliedDoc=current(appliedPid);
        const auto proposalReceipt=db.get("typedProposalReceipts",proposalId),proposalRecord=db.get("typedProposalPreviews",proposalId);
        require(appliedJob["status"]=="completed"&&db.applied("typed-proposal/"+proposalId)&&
            proposalReceipt["referenceAnchor"].toObject()["targetId"]==vIds[1]&&proposalRecord["state"]=="applied"&&
            clip(appliedDoc,vIds[1])["volume"]==.7,"actual proposal receipt/reference stamp missing");
        require(TypedIntent::resolveAppliedProposalReference(appliedJob,proposalRecord,proposalReceipt,appliedDoc)==vIds[1],"actual applied reference failed");
        auto old=proposalReceipt;old.remove("referenceAnchor");
        require(TypedIntent::resolveAppliedProposalReference(appliedJob,proposalRecord,old,appliedDoc).isEmpty(),"old unstamped receipt accepted");
        auto unApplied=proposalRecord;unApplied["state"]="discarded";
        require(TypedIntent::resolveAppliedProposalReference(appliedJob,unApplied,proposalReceipt,appliedDoc).isEmpty(),"discarded record accepted");
        studio.perform("volume",{{"clipId",vIds[0]},{"volume",.9}});const auto appliedManual=current(appliedPid);
        studio.goHome();studio.openProject(original);
        {
            MediaEngine coldMedia;Studio cold(root,&coldMedia);cold.openProject(appliedPid);cold.setActiveConnectionId("local");
            j=done(cold,start(cold,"把刚才那个视频的原声减半",appliedPid));
            require(j["status"]=="completed","explicit applied cold reference not usable");
            requireReceipt(db,j,1);ensureOther(appliedManual,current(appliedPid),{vIds[1]});
            require(clip(current(appliedPid),vIds[1])["volume"]==.35,"applied followup wrong target/value");
        }
        std::cerr<<"CONFIRMED pending actual apply atomic receipt, manual A and cold reference B exact; discarded and unstamped rejected\n";
        // Genuine same-file drift after a valid receipt invalidates source
        // even if the saved project itself has not been rewritten.
        QFile drift(paths[1]);require(drift.open(QIODevice::Append),"fixture source append");drift.write("changed",7);drift.close();
        require(TypedIntent::resolveVerifiedReferenceAnchor(first,firstBasis,journal,committed).isEmpty(),"changed source accepted");
        std::cerr<<"REFERENCE missing/wrong receipt, fake anchor, replacement/changed source, duplicate ID, other project and intervening turn exact\n";
        std::cout<<"SCOPE_GROUNDING PASS\n";return 0;
    }catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<"\n";return 1;}
}
