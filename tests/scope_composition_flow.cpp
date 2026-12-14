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
        const QString mode=argc>1?QString::fromUtf8(argv[1]):QString();
        if(mode.startsWith("--legacy-voice-")){
            for(auto flag:{"ANTCUT_TYPED_INTENT_ENABLE","ANTCUT_STRUCTURED_INTENT_ENABLE","ANTCUT_TYPED_SESSION_ENABLE","ANTCUT_CREATIVE_DRAFT_ENABLE"}){
                if(mode.endsWith("-unset"))qunsetenv(flag);else qputenv(flag,"0");
            }
            require(!TypedIntent::enabled()&&!TypedIntent::structuredEnabled(),"development flags unexpectedly on");
        }
        const bool directOnly=mode=="--direct-only";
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
        studio.newProject("composition fixture originals");
        QVariantList urls;for(auto p:paths)urls.append(QUrl::fromLocalFile(p));studio.importUrls(urls);
        awaitCondition(studio,[&]{return studio.timelineClips().size()==4;});
        const auto original=studio.project()["id"].toString();
        auto fixture=db.get("documents",original);const auto originalHash=TypedIntent::fingerprint(fixture);
        QJsonArray rows;QStringList vIds,mIds;QJsonObject baseAudio;
        int v=0;
        for(auto val:fixture["clips"].toArray()){
            auto row=val.toObject();
            if(row["track"]=="video"){
                row["startMs"]=4000*v++;row["inMs"]=0;row["durationMs"]=4000;row["fadeInMs"]=100;row["fadeOutMs"]=200;
                row["audioFadeInMs"]=100;row["audioFadeOutMs"]=200;row["volume"]=1;
                vIds<<row["id"].toString();rows.append(row);
            }else if(row["track"]=="audio")baseAudio=row;
        }
        require(vIds.size()==3&&!baseAudio.isEmpty(),"import topology");
        for(int i=0;i<3;++i){
            auto a=baseAudio;a["id"]=newId();a["startMs"]=i*4000;a["durationMs"]=4000;a["inMs"]=0;a["volume"]=.5;
            a["libraryAudioKind"]=i==0?"effect":"music";mIds<<a["id"].toString();rows.append(a);
        }
        auto caption=QJsonObject{{"id",newId()},{"track","subtitle"},{"assetId",""},{"startMs",500},{"inMs",0},{"durationMs",1600},
            {"text","今日售价 28 元（会员）"},{"userFacts",QJsonObject{{"manual",true},{"priceNote",QJsonValue::Null}}}};
        const auto capId=caption["id"].toString();rows.append(caption);
        auto cap2=caption;cap2["id"]=newId();cap2["startMs"]=5000;cap2["text"]="现价 45 元，原价 60 元";const auto capId2=cap2["id"].toString();rows.append(cap2);
        auto voice=baseAudio;voice["id"]=newId();voice["track"]="voice";voice["startMs"]=0;voice["durationMs"]=4000;voice["inMs"]=0;voice["volume"]=.8;
        const auto voiceId=voice["id"].toString();rows.append(voice);fixture["clips"]=rows;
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
        struct Probe{QString label,prompt;QJsonObject op,fields;QString selected;};
        const QList<Probe> cases{
            {"reverse-tail-fraction","请从倒数第二段视频的尾部剪去四分之一秒",trim(vIds[1],0,3750),{{"inMs",0},{"durationMs",3750}}},
            {"head-unit","把第三段视频从片头裁掉250ms",trim(vIds[2],250,3750),{{"inMs",250},{"durationMs",3750}}},
            {"dual-edge","第二段镜头的头部裁400毫秒，尾部去掉0.6秒，其他片段不动",trim(vIds[1],400,3000),{{"inMs",400},{"durationMs",3000}}},
            {"audio-edge","倒数第一条音轨从开头移除一秒",trim(mIds[2],1000,3000),{{"inMs",1000},{"durationMs",3000}}},
            {"score-edge","把第一条配乐只保留尾部2秒",trim(mIds[1],2000,2000),{{"inMs",2000},{"durationMs",2000}}},
            {"gain-fraction","第三个视频原声音量减少四分之一",volume(vIds[2],.75),{{"volume",.75}}},
            {"gain-reduce","第2段视频原声音量降低30%",volume(vIds[1],.7),{{"volume",.7}}},
            {"gain-audio-increase","第二条音轨的音量提高百分之二十",volume(mIds[1],.6),{{"volume",.6}}},
            {"gain-score-ratio","第一首背景音乐音量设为原音量的三分之一",volume(mIds[1],.166666667),{{"volume",.166666667}}},
            {"gain-times","把第1段视频音量调为原来的1.2倍",volume(vIds[0],1.2),{{"volume",1.2}}},
            {"voice-role","把第一条配音的音量降低到30%",volume(voiceId,.3),{{"volume",.3}}},
            {"fade-explicit","给第2段视频的开头设置300毫秒淡入，末尾淡出时长设为0.5秒",fade(vIds[1],300,500),{{"fadeInMs",300},{"fadeOutMs",500},{"audioFadeInMs",100},{"audioFadeOutMs",200}}},
            {"fade-cancel","把第1段视频末尾的淡出取消，其他不动",fade(vIds[0],100,0),{{"fadeInMs",100},{"fadeOutMs",0},{"audioFadeInMs",100},{"audioFadeOutMs",200}}},
            {"caption-substring","第一行字幕中的「今日」换成「限时」，不要重排时间线",textOp(capId,"限时售价 28 元（会员）"),{{"text","限时售价 28 元（会员）"},{"startMs",500},{"durationMs",1600}}},
            {"caption-unique","把现有字幕里唯一的「会员」替换为「访客」",textOp(capId,"今日售价 28 元（访客）"),{{"text","今日售价 28 元（访客）"},{"startMs",500},{"durationMs",1600}}},
            {"caption-field","第二条字幕的现价改为19.90元",textOp(capId2,"现价 19.90 元，原价 60 元"),{{"text","现价 19.90 元，原价 60 元"},{"startMs",5000},{"durationMs",1600}}},
            {"scoped-protection","第2段视频的原声静音，第一条音频音量不动，第三段视频画面保持原状",volume(vIds[1],0),{{"volume",0}}},
            {"scoped-fade-audio","第2段视频淡入0.8秒，第二段视频原声音轨保持不变",fade(vIds[1],800,200),{{"fadeInMs",800},{"fadeOutMs",200},{"audioFadeInMs",100},{"audioFadeOutMs",200}}},
            {"same-subject-picture","第2段视频原声音量调到40%，同一段画面不变",volume(vIds[1],.4),{{"volume",.4}}},
            {"different-scope-time","将第三段视频保留前1.5秒，第一条音轨时长不变",trim(vIds[2],0,1500),{{"inMs",0},{"durationMs",1500}}},
            {"caption-number-unit","把第一条字幕中的价格28元改为31元，第一段视频时长保持不变",textOp(capId,"今日售价 31 元（会员）"),{{"text","今日售价 31 元（会员）"},{"startMs",500},{"durationMs",1600}}},
            {"selected-video","把选中的视频原声音量调到40%",volume(vIds[2],.4),{{"volume",.4}},vIds[2]},
            {"selected-caption","将当前选中字幕里的「今日」改成「活动」",textOp(capId,"活动售价 28 元（会员）"),{{"text","活动售价 28 元（会员）"},{"startMs",500},{"durationMs",1600}},capId}
        };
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
            const auto raw=js(QJsonObject{{"reply","fixture proposes, no completion"},{"commands",QJsonArray{}},{"intentSpec",intent},
                {"intentEvidence",QJsonArray{QJsonObject{{"clip_id",id},{"op",op["op"]},{"user_text",prompt}}}}});
            if(argc>1&&QString::fromUtf8(argv[1])=="--baseline-voice-negative")std::cout<<"RAW MODEL "<<raw.toStdString()<<"\n";
            ep.answer(9,0,raw);
        };
        if(mode.startsWith("--legacy-voice-")){
            const auto b=fresh("legacy role proof");const auto pid=b["id"].toString();
            const auto directive=cases[10].prompt;
            const auto jid=start(studio,directive,pid);
            awaitCondition(studio,[&]{return ep.pending!=nullptr||terminal(db.get("jobs",jid));});
            const bool wrong=mode.contains("-wrong-");const auto target=wrong?vIds[0]:voiceId;
            if(ep.pending){
                const auto projected=ep.lastPlan["project"].toObject()["clips"].toArray();
                QString ref=target;
                for(auto v:projected){const auto row=v.toObject();
                    if(row["id"]==target||row["track"]==(wrong?"video":"voice")&&row["startMs"]==0){
                        if(!row["editRef"].toString().isEmpty())ref=row["editRef"].toString();
                        else if(!row["id"].toString().isEmpty())ref=row["id"].toString();
                        break;
                    }
                }
                const auto raw=js(QJsonObject{{"reply","legacy fixture plan"},{"commands",QJsonArray{QJsonObject{{"type","volume"},{"clipId",ref},{"volume",.3}}}}});
                std::cout<<"LEGACY RAW "<<raw.toStdString()<<"\n";ep.answer(9,0,raw);
            }
            // A legitimate provider may receive read-only completion review;
            // reply without mutation if that route asks another question.
            QElapsedTimer timer;timer.start();
            while(!terminal(db.get("jobs",jid))&&timer.elapsed()<20000){
                if(ep.pending)ep.answer(2,0,R"({"reply":"已说明候选，等待宿主实际核验","commands":[]})");
                QCoreApplication::processEvents(QEventLoop::AllEvents,20);QThread::msleep(3);
            }
            const auto j=db.get("jobs",jid);const auto after=current(pid);
            QJsonArray proof;for(auto v:j["commands"].toArray()){
                const auto step=v.toObject()["stepId"].toString();
                proof.append(QJsonObject{{"stepId",step},{"legacyReceipt",db.get("scopedWriteReceipts",jid+"/"+step)},
                    {"appliedMarker",db.applied("delta/"+pid+"/"+jid+"/"+step)}});
            }
            std::cout<<"LEGACY RESULT "<<js(QJsonObject{{"mode",mode},{"status",j["status"]},{"error",j["error"]},{"before",b},{"after",after},
                {"voiceBefore",clip(b,voiceId)},{"voiceAfter",clip(after,voiceId)},{"videoBefore",clip(b,vIds[0])},{"videoAfter",clip(after,vIds[0])},
                {"job",j},{"receipts",proof},{"unchanged",b==after}}).toStdString()<<"\n";
            require(terminal(j),"legacy diagnostic timed out");
            return 0;
        }
        // Explicit diagnostic mode reproduces the original wrong-target
        // authorization with real Studio/SQLite/FFI, not source inspection.
        if(argc>1&&QString::fromUtf8(argv[1])=="--baseline-voice-negative"){
            const auto b=fresh("original voice bug");const auto pid=b["id"].toString();
            const auto directive=cases[10].prompt;
            const auto jid=start(studio,directive,pid);
            awaitCondition(studio,[&]{return ep.pending!=nullptr;});
            const auto bad=volume(vIds[0],.3);reply(directive,bad,{{"volume",.3}});
            const auto j=done(studio,jid);const auto after=current(pid);
            std::cout<<"VOICE BASELINE "<<js(QJsonObject{{"status",j["status"]},{"videoBefore",clip(b,vIds[0])},{"videoAfter",clip(after,vIds[0])},
                {"voiceBefore",clip(b,voiceId)},{"voiceAfter",clip(after,voiceId)},{"jobId",j["id"]}}).toStdString()<<"\n";
            if(j["status"]=="completed"){requireReceipt(db,j,1);require(clip(after,vIds[0])["volume"]==.3&&clip(after,voiceId)==clip(b,voiceId),"unexpected baseline result");
                const auto step=j["commands"].toArray().first().toObject()["stepId"].toString();
                std::cout<<"ATOMIC RECEIPT "<<js(db.get("typedIntentReceipts",j["id"].toString()+"/"+step)).toStdString()<<"\n";}
            return 0;
        }
        int exact=0;for(const auto&c:cases){
            const auto selected=c.selected.isEmpty()?QJsonArray{}:QJsonArray{c.selected};
            const auto b=TypedIntent::freeze(c.prompt,fixture,newId(),selected,0,{},true);
            const auto commands=b["intent"].toObject()["commands"].toArray();
            const bool okay=b["state"]=="proposal"&&commands==QJsonArray{c.op};
            std::cerr<<"DIRECT "<<c.label.toStdString()<<" "<<(okay?"EXACT":"NOT_BOUND")<<" "<<js(QJsonObject{{"state",b["state"]},{"reason",b["reason"]},{"commands",commands}}).toStdString()<<"\n";
            exact+=okay;
        }
        std::cerr<<"DIRECT SUMMARY "<<exact<<"/"<<cases.size()<<"\n";if(directOnly)return 0;
        require(exact==cases.size(),"all authored exact operations not bound");
        auto alterRow=[](QJsonObject doc,const QString&id,const std::function<void(QJsonObject&)>&fn){
            auto rr=doc["clips"].toArray();for(qsizetype i=0;i<rr.size();++i){auto row=rr.at(i).toObject();if(row["id"]==id){fn(row);rr.replace(i,row);break;}}
            doc["clips"]=rr;return doc;
        };
        auto remote=[&](const Probe&c,QJsonObject b,bool accept,bool strict=true){
            const auto pid=b["id"].toString(),target=c.op["clip_id"].toString();
            studio.setSelectedClipId(c.selected.isEmpty()?vIds[0]:c.selected);
            const auto calls=ep.models.size();const auto jid=start(studio,c.prompt,pid);
            awaitCondition(studio,[&]{return ep.pending!=nullptr;});
            reply(c.prompt,c.op,c.fields);const auto j=done(studio,jid);const auto after=current(pid);
            std::cerr<<"NATIVE "<<c.label.toStdString()<<" "<<j["status"].toString().toStdString()<<" "<<j["error"].toString().toStdString()<<"\n";
            require(ep.models.size()==calls+1,"unexpected second provider call");
            if(accept){
                require(j["status"]=="completed","valid exact directive not auto applied "+c.label);requireReceipt(db,j,1);
                ensureOther(b,after,{target});
                QJsonArray beforeOrder,afterOrder;for(auto v:b["clips"].toArray())beforeOrder.append(v.toObject()["id"]);
                for(auto v:after["clips"].toArray())afterOrder.append(v.toObject()["id"]);
                require(beforeOrder==afterOrder,"manual clip ordering drift");
                require(after["revision"].toInteger()==b["revision"].toInteger()+1,"wrong revision");
                auto expected=clip(b,target);const auto actual=clip(after,target);
                for(auto it=c.fields.begin();it!=c.fields.end();++it){require(actual[it.key()]==it.value(),"target wrong "+it.key());expected[it.key()]=it.value();}
                if(c.op["op"]=="trim"){
                    if(!expected.contains("speed"))expected["speed"]=QJsonValue::Null;
                    expected["sourceDurationMs"]=c.fields["durationMs"];
                    const auto len=c.fields["durationMs"].toInteger();
                    for(auto prefix:QStringList{"fade","audioFade"}){
                        const auto i=prefix+"InMs",o=prefix+"OutMs";
                        if(expected.contains(i)||expected.contains(o)){auto in=qMin(len,expected[i].toInteger());expected[i]=in;expected[o]=qMin(len-in,expected[o].toInteger());}
                    }
                }
                require(actual==expected,"unexpected protected target data "+js(expected)+" != "+js(actual));
            }else{
                require(j["status"]!="completed"&&after==b,"wrong/ambiguous target mutated");
                if(strict)require(j["status"]!="awaiting_confirmation","known wrong target staged behind confirmation");
                if(j["status"]=="awaiting_confirmation")require(studio.discardPendingProposal(j["typedPendingProposalId"].toString()),"discard failed");
            }
            require(TypedIntent::fingerprint(current(original))==originalHash,"original fixture project modified");
            return j;
        };
        for(const auto&c:cases)remote(c,fresh(c.label),true);
        // Explicit different media roles, including normal user imported audio
        // with no library role and separated original audio.
        remote(Probe{"effect-role","把第一条音效的音量设为15%",volume(mIds[0],.15),{{"volume",.15}}},fresh("effect"),true);
        auto importedRole=alterRow(fixture,mIds[0],[](QJsonObject&r){r.remove("libraryAudioKind");});
        remote(Probe{"plain-imported-role","把第一条音频的音量提高20%",volume(mIds[0],.6),{{"volume",.6}}},fresh("plain audio role","scope-loopback",importedRole),true);
        auto separated=alterRow(fixture,vIds[0],[](QJsonObject&r){r["audioDetached"]=true;});
        auto originalAudio=baseAudio;const auto separatedId=newId();originalAudio["id"]=separatedId;originalAudio["assetId"]=clip(fixture,vIds[0])["assetId"];
        originalAudio["track"]="audio";originalAudio["startMs"]=0;originalAudio["durationMs"]=4000;originalAudio["inMs"]=0;originalAudio["volume"]=.9;
        originalAudio["separatedFrom"]=vIds[0];originalAudio["videoLane"]="detached";auto separatedRows=separated["clips"].toArray();separatedRows.append(originalAudio);separated["clips"]=separatedRows;
        remote(Probe{"separated-original","把第一条原声音轨的音量调到25%",volume(separatedId,.25),{{"volume",.25}}},fresh("separated original","scope-loopback",separated),true);
        remote(Probe{"attached-original","第2段视频的原声静音",volume(vIds[1],0),{{"volume",0}}},fresh("attached original"),true);
        // Wrong and ambiguous media roles must neither write nor become a
        // pending suggestion of a known wrong target.
        auto wrong=cases[10];wrong.label="wrong-voice-as-video";wrong.op=volume(vIds[0],.3);remote(wrong,fresh("wrong voice"),false);
        auto gone=fixture;QJsonArray goneRows;for(auto v:fixture["clips"].toArray())if(v.toObject()["id"]!=voiceId)goneRows.append(v);gone["clips"]=goneRows;
        wrong.label="missing-voice-as-video";remote(wrong,fresh("missing voice","scope-loopback",gone),false);
        wrong={ "unknown-interview-role","把第一条采访素材的音量调到30%",volume(vIds[0],.3),{{"volume",.3}}};remote(wrong,fresh("unknown interview"),false);
        wrong={"ambiguous-numbered-clip","把第一个片段的音量调到30%",volume(vIds[0],.3),{{"volume",.3}}};remote(wrong,fresh("mixed clip role"),false);
        wrong={"unqualified-sound-line","把第一条声音的音量调到30%",volume(vIds[0],.3),{{"volume",.3}}};remote(wrong,fresh("unqualified sound"),false);
        wrong={"unknown-effect-role","把第一条音效的音量调到30%",volume(mIds[0],.3),{{"volume",.3}}};remote(wrong,fresh("unknown effect","scope-loopback",importedRole),false);
        wrong={"wrong-music-effect","把第二首音乐的音量调到30%",volume(mIds[0],.3),{{"volume",.3}}};remote(wrong,fresh("wrong music"),false);
        wrong={"protected-voice","把第一条配音静音，第一条配音的音量不动",volume(voiceId,0),{{"volume",0}}};remote(wrong,fresh("protected voice"),false);
        auto duplicated=alterRow(fixture,capId2,[](QJsonObject&r){r["text"]="会员另有权益";});
        wrong=cases[14];wrong.label="duplicate-caption-content";remote(wrong,fresh("duplicate caption","scope-loopback",duplicated),false);
        wrong=cases[21];wrong.label="wrong-selected-target";wrong.op=volume(vIds[1],.4);remote(wrong,fresh("wrong selected"),false);
        // Sole independent unlabelled audio can be speech/interview, not
        // necessarily BGM. Explicit actual audio ordinal/selection are legal.
        auto sole=importedRole;QJsonArray soleRows;
        for(auto v:sole["clips"].toArray()){const auto row=v.toObject();if(row["track"]!="audio"||row["id"]==mIds[0])soleRows.append(v);}
        sole["clips"]=soleRows;
        wrong={"sole-unmarked-music","把背景音乐静音",volume(mIds[0],0),{{"volume",0}}};
        remote(wrong,fresh("sole unmarked interview","scope-loopback",sole),false);
        wrong={"sole-unmarked-accompaniment","把独立伴奏的音量设为20%，原声不变",volume(mIds[0],.2),{{"volume",.2}}};
        remote(wrong,fresh("sole unmarked accompaniment","scope-loopback",sole),false);
        remote(Probe{"sole-explicit-audio","把第一条音频的音量设为20%",volume(mIds[0],.2),{{"volume",.2}}},fresh("sole direct audio","scope-loopback",sole),true);
        remote(Probe{"sole-selected-audio","把选中的音频的音量设为20%",volume(mIds[0],.2),{{"volume",.2}},mIds[0]},fresh("sole selected audio","scope-loopback",sole),true);
        // Unknown potential soundtrack is a protection, not a new guessed
        // write target: the requested known video can safely be modified.
        remote(Probe{"preserve-unknown-audio","把第2段视频的原声静音，背景音乐保持不变",volume(vIds[1],0),{{"volume",0}}},fresh("preserve unknown role","scope-loopback",sole),true);
        auto labelled=alterRow(sole,mIds[0],[](QJsonObject&r){r["libraryAudioKind"]="music";});
        remote(Probe{"sole-proven-music","把背景音乐静音",volume(mIds[0],0),{{"volume",0}}},fresh("sole proven music","scope-loopback",labelled),true);
        // Real user interleaving and cold context. Only explicit edited
        // reference can skip a completed zero-write target-free answer.
        auto query=[&](Studio&s,const QString&pid,const QString&prompt){
            auto jid=start(s,prompt,pid);awaitCondition(s,[&]{return ep.pending!=nullptr;});
            const auto con=ep.lastPlan["typedIntentContract"].toObject();
            require(con["mode"]=="propose","expected typed query contract");
            const auto raw=js(QJsonObject{{"reply","可通过撤销按钮回到上一步。"},{"commands",QJsonArray{}},{"intentEvidence",QJsonArray{}},
                {"intentSpec",QJsonObject{{"schema_version",1},{"binding",con["binding"]},{"kind","query"},{"objective",prompt},
                    {"target_ids",QJsonArray{}},{"commands",QJsonArray{}},{"postconditions",QJsonArray{}},{"export_ticket_id",QJsonValue::Null},{"clarification",QJsonValue::Null}}}});
            ep.answer(3,0,raw);auto j=done(s,jid);
            require(j["status"]=="completed"&&j["typedReadOnlyAnswer"].toBool()&&j["stage"]=="dialogue_answer","query not genuinely completed no-write");
        };
        auto history=fresh("verified edited reference");
        const auto historyPid=history["id"].toString();
        remote(Probe{"history-first","把第2段视频原声音量调到60%",volume(vIds[1],.6),{{"volume",.6}}},history,true);
        studio.perform("volume",{{"clipId",vIds[0]},{"volume",.8}});
        const auto manual=current(historyPid);
        query(studio,historyPid,"视频剪辑怎么撤销？");require(current(historyPid)==manual,"query changed draft");
        studio.goHome();studio.openProject(original);
        {
            MediaEngine coldMedia;Studio cold(root,&coldMedia);cold.openProject(historyPid);cold.setActiveConnectionId("scope-loopback");cold.setSelectedClipId(vIds[2]);
            const auto prompt=QStringLiteral("把上次改过的视频原声减半");
            auto jid=start(cold,prompt,historyPid);awaitCondition(cold,[&]{return ep.pending!=nullptr;});
            require(ep.lastPlan["typedIntentContract"].toObject()["verifiedReferenceTargetId"]==vIds[1],"explicit prior projection lost");
            reply(prompt,volume(vIds[1],.3),{{"volume",.3}});const auto result=done(cold,jid);requireReceipt(db,result,1);
            require(result["status"]=="completed"&&clip(current(historyPid),vIds[1])["volume"]==.3,"explicit prior wrong");
            ensureOther(manual,current(historyPid),{vIds[1]});const auto edited=current(historyPid);
            cold.undoRound();require(current(historyPid)["clips"]==manual["clips"],"undo lost unrelated user edit");
            cold.redo();require(current(historyPid)["clips"]==edited["clips"],"redo exact reference result");
        }
        studio.openProject(historyPid);studio.setActiveConnectionId("scope-loopback");
        query(studio,historyPid,"第三段视频时长是多少？");
        auto afterSpecific=current(historyPid);
        auto blocked=Probe{"ambiguous-intervening-query","把上次改过的视频静音",volume(vIds[1],0),{{"volume",0}}};
        remote(blocked,afterSpecific,false);
        auto generic=fresh("generic pronoun after unrelated query");const auto genericPid=generic["id"].toString();
        remote(Probe{"generic-history-first","把第2段视频原声音量调到60%",volume(vIds[1],.6),{{"volume",.6}}},generic,true);
        query(studio,genericPid,"视频剪辑怎么撤销？");
        remote(Probe{"generic-pronoun-does-not-skip","把它静音",volume(vIds[1],0),{{"volume",0}}},current(genericPid),false);
        // Actual pre-pilot legacy scoped edit receipt is a real previous
        // target; new typed scope may use it but no unverified marker.
        auto legacy=fresh("legacy actual scoped proof");const auto legacyPid=legacy["id"].toString();
        qputenv("ANTCUT_TYPED_INTENT_ENABLE","0");
        const QString legacyPrompt="第二段太长了，节奏快一点";
        auto priorJ=start(studio,legacyPrompt,legacyPid);
        awaitCondition(studio,[&]{return ep.pending!=nullptr;});
        ep.answer(3,0,R"({"reply":"候选缩短","commands":[{"type":"trim","clipId":"C2","inMs":0,"durationMs":3000}]})");
        auto prior=done(studio,priorJ);const auto actualLegacy=current(legacyPid);
        require(prior["status"]=="completed"&&prior["scopeReferenceAnchor"].toObject()["targetId"]==vIds[1]&&
            clip(actualLegacy,vIds[1])["durationMs"]==3000,"legacy actual scoped target receipt absent");
        const auto scopedStep=prior["scopeBoundSteps"].toArray().first().toObject()["stepId"].toString();
        const auto scopedProof=db.get("scopedWriteReceipts",priorJ+"/"+scopedStep);
        require(db.applied("delta/"+legacyPid+"/"+priorJ+"/"+scopedStep)&&!scopedProof.isEmpty(),"legacy actual receipt marker");
        qputenv("ANTCUT_TYPED_INTENT_ENABLE","1");studio.perform("volume",{{"clipId",vIds[0]},{"volume",.75}});
        const auto legacyManual=current(legacyPid);
        remote(Probe{"legacy-to-typed-reference","把上次改过的视频原声音量调到40%",volume(vIds[1],.4),{{"volume",.4}}},legacyManual,true);
        std::cerr<<"REFERENCE actual typed cold+target-free query/undo/redo, target-specific query refused, legacy scoped receipt→typed exact\n";
        // Generate one distinct actual voice source for audible isolation.
        const auto spoken=scratch.filePath("distinct-voice.wav");
        require(QProcess::execute("ffmpeg",{"-nostdin","-v","error","-f","lavfi","-i","sine=frequency=1100:sample_rate=48000:duration=4","-c:a","pcm_s16le",spoken})==0,"distinct voice");
        auto mediaDoc=fresh("actual media role proof");
        const auto mediaPid=mediaDoc["id"].toString();
        const auto oldAssets=mediaDoc["assets"].toArray().size();
        studio.importBinUrls(QVariantList{QUrl::fromLocalFile(spoken)});
        awaitCondition(studio,[&]{return current(mediaPid)["assets"].toArray().size()==oldAssets+1;});
        mediaDoc=current(mediaPid);QString voiceAsset;
        for(auto v:mediaDoc["assets"].toArray())if(QFileInfo(v.toObject()["path"].toString()).canonicalFilePath()==QFileInfo(spoken).canonicalFilePath())voiceAsset=v.toObject()["id"].toString();
        require(!voiceAsset.isEmpty(),"actual imported voice asset absent");
        mediaDoc=alterRow(mediaDoc,voiceId,[&](QJsonObject&r){r["assetId"]=voiceAsset;});
        mediaDoc["revision"]=mediaDoc["revision"].toInteger()+1;db.saveDocument(mediaDoc);studio.goHome();studio.openProject(mediaPid);studio.setActiveConnectionId("scope-loopback");
        mediaDoc=current(mediaPid);
        QHash<QString,QString> sourceHash;
        for(auto val:mediaDoc["assets"].toArray()){const auto path=val.toObject()["path"].toString();sourceHash[path]=hashFile(path);}
        QString sourceOfVideo;
        for(auto val:mediaDoc["assets"].toArray())if(val.toObject()["id"]==clip(mediaDoc,vIds[0])["assetId"])sourceOfVideo=val.toObject()["path"].toString();
        const auto index=QFileInfo(sourceOfVideo).baseName().section('-',-1).toInt();const int firstTone=240+200*index;
        auto exportDraft=[&](QString label){
            auto path=scratch.filePath(label+".mp4");studio.exportTo(QUrl::fromLocalFile(path));
            awaitCondition(studio,[&]{return QFileInfo(path).size()>0&&!media.exporting();});
            bool completed=false;for(auto v:db.list("exports")){auto r=v.toObject();if(r["path"]==path&&r["status"]=="completed")completed=true;}
            require(completed&&MediaEngine::probe(path)["durationMs"].toInteger()>=11800,"actual export not finished");return path;
        };
        auto pcm=[&](QString path,double at,double len){
            QProcess ff;ff.start("ffmpeg",{"-nostdin","-v","error","-ss",QString::number(at),"-i",path,"-t",QString::number(len),"-map","0:a:0","-ac","1","-ar","8000","-f","f32le","-"});
            require(ff.waitForFinished(30000)&&ff.exitCode()==0,"actual PCM decode");const auto bytes=ff.readAllStandardOutput();
            require(bytes.size()>1000&&bytes.size()%4==0,"actual PCM empty");return bytes;
        };
        auto magnitude=[&](const QByteArray&bytes,int hz){
            double x=0,y=0;const auto n=bytes.size()/4;
            for(qsizetype i=0;i<n;++i){float f;memcpy(&f,bytes.constData()+i*4,4);double phase=6.283185307179586*hz*i/8000.;x+=f*cos(phase);y+=f*sin(phase);}
            return hypot(x,y)/n;
        };
        auto pixels=[&](QString path,double at){
            QProcess ff;ff.start("ffmpeg",{"-nostdin","-v","error","-ss",QString::number(at),"-i",path,"-frames:v","1","-vf","scale=160:90","-pix_fmt","rgb24","-f","rawvideo","-"});
            require(ff.waitForFinished(30000)&&ff.exitCode()==0,"actual video decode");auto bytes=ff.readAllStandardOutput();require(bytes.size()==160*90*3,"frame decode");return bytes;
        };
        auto mae=[](const QByteArray&a,const QByteArray&b){require(a.size()==b.size()&&!a.isEmpty(),"frame shape");double n=0;for(qsizetype i=0;i<a.size();++i)n+=std::abs(int(uchar(a[i]))-int(uchar(b[i])));return n/a.size();};
        const auto beforeOutput=exportDraft("before");
        wrong=cases[10];wrong.op=volume(vIds[0],.3);wrong.label="media-wrong-voice";
        remote(wrong,mediaDoc,false);const auto rejectedOutput=exportDraft("rejected");
        require(pcm(beforeOutput,.7,1)==pcm(rejectedOutput,.7,1),"negative-control PCM unexpectedly changed");
        remote(cases[10],mediaDoc,true);const auto voiceOutput=exportDraft("voice");
        const auto beforePcm=pcm(beforeOutput,.7,1),voicePcm=pcm(voiceOutput,.7,1);
        const auto voiceRatio=magnitude(voicePcm,1100)/magnitude(beforePcm,1100);
        const auto videoRatio=magnitude(voicePcm,firstTone)/magnitude(beforePcm,firstTone);
        const auto effectRatio=magnitude(voicePcm,700)/magnitude(beforePcm,700);
        require(voiceRatio>.32&&voiceRatio<.43&&videoRatio>.92&&videoRatio<1.08&&effectRatio>.92&&effectRatio<1.08,"real voice vs other audio isolation");
        require(mae(pixels(beforeOutput,1.0),pixels(voiceOutput,1.0))<2.0,"voice change altered picture");
        const auto beforeFade=current(mediaPid);remote(cases[11],beforeFade,true);const auto fadeOutput=exportDraft("fade");
        require(pcm(voiceOutput,4.2,1)==pcm(fadeOutput,4.2,1),"visual fade altered actual original sound");
        require(mae(pixels(voiceOutput,4.1),pixels(fadeOutput,4.1))>3,"visual fade not audible-independent actual picture change");
        const auto beforeCaption=current(mediaPid);remote(cases[13],beforeCaption,true);const auto captionAfter=current(mediaPid);const auto captionOutput=exportDraft("caption");
        require(pcm(fadeOutput,.7,1)==pcm(captionOutput,.7,1),"caption altered original sound");
        require(mae(pixels(fadeOutput,1.0),pixels(captionOutput,1.0))>.1,"literal caption visual not visible");
        studio.undoRound();require(current(mediaPid)["clips"]==beforeCaption["clips"],"media undo exact");
        const auto undoOutput=exportDraft("undo");studio.redo();require(current(mediaPid)["clips"]==captionAfter["clips"],"media redo exact");
        const auto redoOutput=exportDraft("redo");
        require(pcm(undoOutput,.7,1)==pcm(fadeOutput,.7,1)&&pcm(redoOutput,.7,1)==pcm(captionOutput,.7,1),"actual undo redo PCM");
        require(mae(pixels(undoOutput,1.0),pixels(fadeOutput,1.0))<2&&mae(pixels(redoOutput,1.0),pixels(captionOutput,1.0))<2,"actual undo redo picture");
        studio.goHome();studio.openProject(original);
        {MediaEngine coldMedia;Studio cold(root,&coldMedia);cold.openProject(mediaPid);require(current(mediaPid)["clips"]==captionAfter["clips"],"physical cold document exact");}
        for(auto it=sourceHash.begin();it!=sourceHash.end();++it)require(hashFile(it.key())==it.value(),"synthetic original bytes changed");
        const auto capture=qEnvironmentVariable("ANTCUT_SCOPE_COMPOSE_CAPTURE_DIR");
        if(!capture.isEmpty()){
            QDir().mkpath(capture);
            for(auto path:QStringList{beforeOutput,rejectedOutput,voiceOutput,fadeOutput,captionOutput,undoOutput,redoOutput})
                require(QFile::copy(path,QDir(capture).filePath(QFileInfo(path).fileName())),"preserve independent media proof");
        }
        std::cout<<"MEDIA real outputs 7, voice ratio "<<voiceRatio<<", video "<<videoRatio<<", effect "<<effectRatio<<", correct role + wrong zero-write PCM + fade + captions + undo/redo/cold/source byte exact\n";
        std::cout<<"SCOPE_COMPOSITION_NATIVE PASS\n";return 0;
    }catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<"\n";return 1;}
}
