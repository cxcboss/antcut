// Native terminal truth via independent synthetic loopback and real Studio, not
// provider-generated success strings. Run receipt and control cases even when
// the initial false-success regression is present.
#define main previous_terminal_chat_main
#include "chat_routing.cpp"
#undef main
#include "editoutcome.h"
#include "scopeevidence.h"
#include "typedintent.h"
#include <QCryptographicHash>
#include <iostream>

namespace {
QJsonObject jobFor(Store&db,const QString&pid,const QString&prompt){
    for(const auto&v:db.list("jobs")){const auto j=v.toObject();
        if(j.value("scope")==pid&&j.value("prompt")==prompt)return j;}
    return {};
}
bool terminal(const QJsonObject&j){
    return QStringList{"completed","failed","awaiting_input","cancelled","paused"}.contains(j.value("status").toString());
}
QByteArray digest(const QString&path){
    QFile f(path);require(f.open(QIODevice::ReadOnly),"source open");
    QCryptographicHash h(QCryptographicHash::Sha256);require(h.addData(&f),"source hash");return h.result();
}
}
int main(int argc,char**argv){
    QGuiApplication app(argc,argv);app.setQuitOnLastWindowClosed(false);
    for(auto flag:{"ANTCUT_TYPED_INTENT_ENABLE","ANTCUT_STRUCTURED_INTENT_ENABLE","ANTCUT_CREATIVE_DRAFT_ENABLE",
        "ANTCUT_OWNER_ROUTE_ENABLE","ANTCUT_CLAUSE_AUTHORITY_ENABLE","ANTCUT_TARGET_ENABLE","ANTCUT_READ_EVIDENCE_SELECTION_ENABLE"})
        qputenv(flag,"0");
    int failures=0;
    try{
        QTemporaryDir area;require(area.isValid(),"synthetic root");
        QVariantList urls;QMap<QString,QByteArray> originals;
#ifdef Q_OS_WIN
        const auto encoder="libopenh264";
#else
        const auto encoder="libx264";
#endif
        for(int index=0;index<2;++index){
            const auto path=area.filePath(QString("terminal-%1.mp4").arg(index));
            require(QProcess::execute("ffmpeg",{"-nostdin","-v","error","-f","lavfi","-i",
                index?"color=lime:s=160x90:r=25:d=3":"color=orange:s=160x90:r=25:d=3","-f","lavfi","-i",
                "sine=frequency=500:sample_rate=48000:duration=3","-threads","1","-c:v",encoder,"-pix_fmt","yuv420p","-c:a","aac","-shortest",path})==0,"media generate");
            urls.append(QUrl::fromLocalFile(path));originals[path]=digest(path);
        }
        require(ClauseCertificate::terminalEditSyntax("给第一段画面套个冷色滤镜")&&
            ClauseCertificate::terminalEditSyntax("为第2个镜头加一点暗角")&&
            !ClauseCertificate::terminalEditSyntax("给第二段画面加颗粒感会怎样？")&&
            !ClauseCertificate::terminalEditSyntax("给第二段画面加过颗粒感")&&
            !ClauseCertificate::terminalEditSyntax("稍后我给第二段画面加点颗粒感")&&
            !ClauseCertificate::terminalEditSyntax("不要给第二段画面加颗粒感")&&
            !ClauseCertificate::terminalEditSyntax("如果你给第二段画面加点颗粒感")&&
            !ClauseCertificate::terminalEditSyntax("等我确认后，给第二段画面加点颗粒感")&&
            !ClauseCertificate::terminalEditSyntax("给第二段画面加点颗粒感，先别动草稿")&&
            ClauseCertificate::terminalEditSyntax("给第二段画面加点颗粒感，然后现在有几个镜头？")&&
            ClauseCertificate::terminalEditSyntax("给第二段画面套个冷色滤镜。稍后我再自己处理字幕")&&
            ClauseCertificate::terminalEditSyntax("之前做过一份备份。给第二段画面加点颗粒感"),
            "terminal-only independent present action, not pure read/held/historical/conditional");
        for(const auto mode:QStringList{"implicit-edit","explicit-edit","concrete-ambiguity","supported-edit","metadata-read","partial",
            "implicit-other-operation","false-done-question","known-property","wrong-property","other-ambiguity","read-counterfactual","historical",
            "future","negative","mixed-query","pure-howto","typed-noop"}){
            try{
                QTemporaryDir sandbox;require(sandbox.isValid(),"isolated store");
                MediaEngine media;Studio studio(sandbox.path(),&media);Store db(sandbox.path());Endpoint ep;
                studio.newProject("terminal receipt fixture");studio.importUrls(urls);
                awaitCondition(studio,[&]{return studio.timelineClips().size()==2&&!studio.busy();});
                const auto pid=studio.projectId();auto before=db.get("documents",pid);
                const auto second=before.value("clips").toArray().at(1).toObject().value("id").toString();
                require(studio.saveConnection({{"id","terminal-test"},{"name","synthetic loopback"},{"kind","api"},
                    {"endpoint",ep.url()},{"model","model-alpha"},{"vision",false},{"visionAuto",false}}),studio.error());
                studio.setActiveConnectionId("terminal-test");
                QString prompt,response;QJsonArray commands;
                if(mode=="implicit-edit"){prompt="给第二段画面加一点颗粒感";response="已添加颗粒效果。";}
                if(mode=="explicit-edit"){prompt="把第二段视频做成三重曝光";response="三重曝光已经完成。";}
                if(mode=="implicit-other-operation"){prompt="给第一段画面套个冷色滤镜";response="已套好滤镜。";}
                if(mode=="false-done-question"){prompt="为第2个镜头加一点暗角";response="已经处理完了？";}
                if(mode=="concrete-ambiguity"){prompt="调整第二段视频的声音";response="目标音量是多少？";}
                if(mode=="known-property"){prompt="把第2个视频音量调到50%";response="目标音量是多少？";}
                if(mode=="wrong-property"){prompt="调整第二段视频的声音";response="目标播放速度是多少？";}
                if(mode=="other-ambiguity"){prompt="调整第二段视频的播放速度";response="目标播放速度是多少？";}
                if(mode=="read-counterfactual"){prompt="给第二段画面加颗粒感会怎样？";response="颗粒感会使画面更粗粝。";}
                if(mode=="historical"){prompt="给第二段画面加过颗粒感";response="明白，目前不改动。";}
                if(mode=="future"){prompt="稍后我给第二段画面加点颗粒感";response="明白，目前不改动。";}
                if(mode=="negative"){prompt="不要给第二段画面加颗粒感";response="明白，不添加效果。";}
                if(mode=="mixed-query"){prompt="给第二段画面加点颗粒感，然后现在有几个镜头？";response="颗粒感已加好，现在有两个镜头。";}
                if(mode=="pure-howto"){prompt="怎么给第二段画面加颗粒感？";response="需要使用画面效果设置。";}
                if(mode=="supported-edit"||mode=="typed-noop"){prompt="把第2个视频静音";response="候选静音。";
                    commands.append(QJsonObject{{"type","volume"},{"clipId","C2"},{"volume",0}});}
                if(mode=="metadata-read"){prompt="当前视频有几个片段？";response="当前时间线有两个片段。";}
                if(mode=="partial"){prompt="帮我剪掉开头1秒，再让原声静音。";response="两项已经完成。";
                    commands.append(QJsonObject{{"type","trim"},{"clipId","C1"},{"inMs",1000},{"durationMs",2000}});}
                require(studio.send(prompt),studio.error());
                int posts=0,aux=0;QJsonObject j;
                while(true){
                    awaitCondition(studio,[&]{return ep.pending||terminal(jobFor(db,pid,prompt));});
                    if(!ep.pending){j=jobFor(db,pid,prompt);break;}
                    require(posts+aux<5,"excess provider calls");
                    if(ep.imageCount>0&&!ep.lastPlan.value("prompt").isString()){
                        QJsonArray d;for(int i=0;i<ep.imageCount;++i)d.append("合成色块");
                        ep.answer(1,0,QString::fromUtf8(QJsonDocument(QJsonObject{{"descriptions",d}}).toJson(QJsonDocument::Compact)));++aux;
                    }else{
                        require(ep.lastPlan.value("prompt")==prompt,"current owner request bound to loopback");
                        ep.answer(1,0,QString::fromUtf8(QJsonDocument(QJsonObject{{"reply",response},{"commands",commands}}).toJson(QJsonDocument::Compact)));++posts;
                    }
                }
                const auto after=db.get("documents",pid);const auto jid=j.value("id").toString();
                const bool written=db.hasRoundEdits(pid,jid);
                std::cerr<<"TERMINAL_NATIVE "<<mode.toStdString()<<" status="<<j.value("status").toString().toStdString()
                    <<" cert="<<j.value("turnExecutionContract").toObject().value("kind").toString().toStdString()
                    <<" round="<<written<<" unchanged="<<(after==before)<<" calls="<<posts
                    <<" reply="<<j.value("reply").toString().toStdString()<<" error="<<j.value("error").toString().toStdString()<<"\n";
                if(mode=="supported-edit"||mode=="typed-noop"){
                    require(j.value("status")=="completed"&&written&&ScopeEvidence::referenceRow(after,second).value("volume")==0,
                        "supported native edit not saved");
                    require(after.value("clips").toArray().first()==before.value("clips").toArray().first()&&after.value("assets")==before.value("assets"),"peer/source changed");
                    const auto step=j.value("commands").toArray().first().toObject().value("stepId").toString();
                    require(!step.isEmpty()&&db.applied(jid+"/"+step)&&db.applied("delta/"+pid+"/"+jid+"/"+step),"actual receipt markers missing");
                    if(mode=="typed-noop"){
                        qputenv("ANTCUT_TYPED_INTENT_ENABLE","1");qputenv("ANTCUT_STRUCTURED_INTENT_ENABLE","1");
                        studio.setActiveConnectionId("terminal-test");
                        const QString noopPrompt="不要去掉视频的画面，只让第2段无声";
                        const auto calls=ep.models.size();require(studio.send(noopPrompt),studio.error());
                        awaitCondition(studio,[&]{return ep.pending||terminal(jobFor(db,pid,noopPrompt));});
                        const auto noop=jobFor(db,pid,noopPrompt);
                        require(!ep.pending&&noop.value("status")=="completed"&&noop.value("typedAlreadySatisfied").toBool()&&
                            db.get("documents",pid)==after&&!db.hasRoundEdits(pid,noop.value("id").toString())&&
                            ep.models.size()==calls,"existing exact deterministic no-op changed draft or called provider");
                    }else{studio.undo();require(db.get("documents",pid).value("clips")==before.value("clips"),"native undo failed");}
                }else if(mode=="partial"){
                    require(j.value("status")=="failed"&&written&&j.value("outcomePartial").toBool()&&after!=before&&
                        after.value("clips").toArray().first().toObject().value("durationMs")==2000,"partial native receipt falsely treated as complete");
                }else{
                    require(after==before&&!written&&!j.value("outcomePartial").toBool()&&j.value("outputPath").toString().isEmpty(),
                        "zero-write request unexpectedly mutated draft/artifact");
                    if(QStringList{"metadata-read","read-counterfactual","historical","future","negative","pure-howto"}.contains(mode))
                        require(j.value("status")=="completed","read/held consultation failed");
                    else if(mode=="concrete-ambiguity"||mode=="other-ambiguity")
                        require(j.value("status")=="awaiting_input"&&j.value("needsInputQuestion")==response&&posts==1&&
                            db.applied("dialogue-terminal/"+jid),"concrete missing value not surfaced promptly");
                    else if(mode=="mixed-query")
                        require((j.value("status")=="awaiting_input"||j.value("status")=="failed")&&
                            !j.value("outcomeVerified").toBool()&&j.value("reply")!=response,
                            "separate read question discharged unexecuted current edit");
                    else if(mode=="known-property"||mode=="wrong-property")
                        require(j.value("status")=="failed"&&!j.value("needsInputQuestion").isString()&&!db.applied("dialogue-terminal/"+jid),
                            "already provided or unrelated property was treated as new ambiguity");
                    else require(j.value("status")=="failed"&&!j.value("outcomeVerified").toBool()&&
                        !j.value("reply").toString().contains("已经完成")&&j.value("reply")!=response,
                        "user edit falsely completed solely on provider claim");
                }
            }catch(const std::exception&e){++failures;std::cerr<<"TERMINAL_FAILURE "<<mode.toStdString()<<": "<<e.what()<<"\n";}
        }
        for(auto it=originals.cbegin();it!=originals.cend();++it)require(digest(it.key())==it.value(),"source bytes altered");
        return failures?1:0;
    }catch(const std::exception&e){std::cerr<<e.what()<<"\n";return 1;}
}
