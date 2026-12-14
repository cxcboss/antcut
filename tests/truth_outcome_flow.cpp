// Actual native Studio terminal outcome tests. Fake provider only on loopback.
// Asserts job state AND persisted draft; never treats generated prose as proof.
#define main previous_chat_routing_main
#include "chat_routing.cpp"
#undef main
#include "editoutcome.h"
#include "core/store.h"
#include "core/edits.h"
#include <iostream>

int main(int argc,char**argv){
    QGuiApplication app(argc,argv);app.setQuitOnLastWindowClosed(false);
    // Test the general legacy path independently of the optional typed pilot.
    qputenv("ANTCUT_TYPED_INTENT_ENABLE","0");
    try{
        QTemporaryDir d;require(d.isValid(),"scratch unavailable");
        QStringList assets;
#ifdef Q_OS_WIN
        constexpr auto encoder="libopenh264";
#else
        constexpr auto encoder="libx264";
#endif
        for(int i=0;i<3;++i){
            auto file=d.filePath(QString("synthetic-%1.mp4").arg(i));
            require(QProcess::execute("ffmpeg",{"-nostdin","-v","error","-f","lavfi","-i","color=blue:s=160x90:r=30:d=4",
                "-f","lavfi","-i","sine=frequency=400:sample_rate=48000:duration=4","-c:v",encoder,"-c:a","aac","-t","4",file})==0,"synthetic source unavailable");
            assets.append(file);
        }
        MediaEngine media;Studio studio(d.filePath("studio"),&media);Store db(d.filePath("studio"));Endpoint ep;
        studio.newProject("truth source");
        QVariantList urls;for(const auto&path:assets)urls.append(QUrl::fromLocalFile(path));
        studio.importUrls(urls);awaitCondition(studio,[&]{return studio.timelineClips().size()==3;});
        auto reference=db.get("documents",studio.project()["id"].toString());
        QJsonArray rows=reference["clips"].toArray();rows.append(QJsonObject{{"id","existing-caption"},{"track","subtitle"},{"assetId",""},
            {"startMs",1000},{"inMs",0},{"durationMs",800},{"text","原价39元"}});
        reference["clips"]=rows;
        auto fresh=[&](QString label,QString connection="local"){
            auto doc=reference;doc["name"]=label;doc["id"]=newId();doc["revision"]=0;db.saveDocument(doc);
            studio.openProject(doc["id"].toString());studio.setActiveConnectionId(connection);
            return db.get("documents",doc["id"].toString());
        };
        auto getJob=[&](const QString&pid,const QString&prompt){
            for(auto v:db.list("jobs")){auto j=v.toObject();if(j["projectId"]==pid&&j["prompt"]==prompt)return j;}
            return QJsonObject{};
        };
        auto isDone=[](QJsonObject j){return QStringList{"completed","failed","cancelled"}.contains(j["status"].toString());};
        auto executeLocal=[&](QString prompt,QJsonObject before,bool editExpected){
            require(studio.send(prompt),studio.error());const auto id=before["id"].toString();
            awaitCondition(studio,[&]{return isDone(getJob(id,prompt));});
            const auto j=getJob(id,prompt),after=db.get("documents",id);
            std::cerr<<"TRUTH_DIAG "<<prompt.toStdString()<<" status="<<j["status"].toString().toStdString()
                <<" error="<<j["error"].toString().toStdString()<<" unchanged="<<(before["clips"]==after["clips"])<<"\n";
            if(editExpected){
                require(j["status"]!="completed"||before["clips"]!=after["clips"],"unexecuted user edit marked completed: "+prompt);
                if(before["clips"]==after["clips"])require(j["status"]=="failed"&&!j["error"].toString().isEmpty(),"zero-write action not reported");
            }else require(j["status"]=="completed"&&before["clips"]==after["clips"],"read-only question incorrectly failed or changed");
            std::cerr<<prompt.toStdString()<<" => "<<j["status"].toString().toStdString()<<"\n";
            return j;
        };
        const QStringList actions{
            "第二个视频开场有点拖，把头上那半秒去掉，其他别动。",
            "第二条画面我留着，只要把它原音关掉。",
            "不要静音第一条视频，第三条视频声音降成原来一半。",
            "从第二个视频末尾拿掉0.8秒，不要连着挪后面那条。",
            "第三段只留最后1秒，前面的镜头不改。",
            "第一个保留前2秒，第三个静音，第二个不用处理。",
            "将第二条视频整个删除，不是删第三条，也别自动收拢空白。",
            "第二条视频先淡入0.4秒，结尾淡出0.6秒。",
            "中间视频原声关了，但背景声轨不要变。",
            "把第一行字幕变成「现价23元」，开始和结束时刻保持。",
            "价格不要改成28，只把第一行现有文字改成「现价23元」；不要重新听写声音。"
        };
        int zero=0;for(const auto&prompt:actions){
            require(!EditOutcome::expected(prompt,true).isEmpty(),"positive completion expectation lost");
            const auto before=fresh("local unsupported action");
            const auto result=executeLocal(prompt,before,true);
            if(db.get("documents",before["id"].toString())["clips"]==before["clips"])++zero;
        }
        require(zero==actions.size(),"baseline held-out replay must be no-write in this legacy route");
        for(auto query:QStringList{"怎么把第二个视频开头剪去半秒？先告诉我做法。","第二条原声不用静音。","我想问怎么把第3段删除","剪掉第3段会不会损失必要信息？"}){
            require(EditOutcome::expected(query,true).isEmpty(),"consultation classified as required edit");
            executeLocal(query,fresh("read-only consultation"),false);
        }
        require(studio.saveConnection({{"id","truth-loopback"},{"name","truth fixture"},{"endpoint",ep.url()},{"kind","api"},{"model","model-alpha"},{"vision",false}}),studio.error());
        auto runProvider=[&](QString prompt,QJsonObject before,QJsonObject reply){
            const auto pid=before["id"].toString();require(studio.send(prompt),studio.error());
            awaitCondition(studio,[&]{return ep.pending!=nullptr;});
            ep.answer(1,0,QString::fromUtf8(QJsonDocument(reply).toJson(QJsonDocument::Compact)));
            awaitCondition(studio,[&]{return isDone(getJob(pid,prompt));});
            return getJob(pid,prompt);
        };
        auto before=fresh("empty provider claims success","truth-loopback");
        auto failed=runProvider("第二条画面我留着，只要把它原音关掉。",before,{{"reply","已全部剪完。"},{"commands",QJsonArray{}}});
        require(failed["status"]=="failed"&&failed["outcomeNotVerified"].toBool()&&failed["phase"]=="未执行"&&
            db.get("documents",before["id"].toString())["clips"]==before["clips"],"model prose replaced evidence");
        before=fresh("scoped partial provider plan","truth-loopback");
        const auto unchanged=before["clips"].toArray();
        failed=runProvider("把第1段视频前面的1秒去掉，把第3段静音。",before,{{"reply","已处理两项。"},{"commands",QJsonArray{QJsonObject{{"type","trim"},{"clipId","C1"},{"inMs",1000},{"durationMs",3000}}}}});
        require(failed["status"]=="failed"&&db.get("documents",before["id"].toString())["clips"].toArray()==unchanged,
            "unbound compound scoped plan wrote a partial guess");
        before=fresh("broad legacy partial provider plan","truth-loopback");
        failed=runProvider("帮我剪掉开头1秒，再让原声静音。",before,{{"reply","已处理两项。"},{"commands",QJsonArray{QJsonObject{{"type","trim"},{"clipId","C1"},{"inMs",1000},{"durationMs",3000}}}}});
        const auto actual=db.get("documents",before["id"].toString())["clips"].toArray();
        require(failed["status"]=="failed"&&failed["outcomePartial"].toBool()&&failed["phase"]=="部分已保存"&&
            actual.at(0).toObject()["durationMs"]==3000&&actual.at(0).toObject()["inMs"]==1000,
            "actual broad partial edit marked complete or discarded saved draft");
        // Independent newly observed wrong-write and false-completion regressions.
        const QStringList scopedStops{
          "第一行字幕写成「实际售价23元」，原视频声画及字幕长度保持。",
          "只移走第二个视频整段，时间轴留下它原来的空位，不重排其他片段。",
          "第二个视频原声不要动，留下从现在的入点开始的3秒。"
        };
        for(const auto &prompt:scopedStops){
            before=fresh("legacy unresolved scope");
            const auto result=executeLocal(prompt,before,true);
            require(result["status"]=="failed"&&db.get("documents",before["id"].toString())["clips"]==before["clips"],
                "unresolved existing scope wrote or falsely completed");
        }
        before=fresh("wrong new caption proposal","truth-loopback");
        failed=runProvider(scopedStops.first(),before,{{"reply","已改指定字幕。"},{"commands",QJsonArray{
            QJsonObject{{"type","subtitle"},{"text","实际售价23元"},{"startMs",0},{"durationMs",1700}}}}});
        require(failed["status"]=="failed"&&db.get("documents",before["id"].toString())["clips"]==before["clips"],"replacement fell back to append");
        for(int mode:{0,1}){
            before=fresh("legacy wrong simple target or effect","truth-loopback");
            const QJsonObject proposed=mode==0?QJsonObject{{"type","remove"},{"clipId","C1"}}:
                QJsonObject{{"type","volume"},{"clipId","C2"},{"volume",0}};
            failed=runProvider("删除第2个视频",before,{{"reply","已删除。"},{"commands",QJsonArray{proposed}}});
            require(failed["status"]=="failed"&&db.get("documents",before["id"].toString())["clips"]==before["clips"],"legacy guessed target/effect wrote");
        }
        before=fresh("legacy correct simple mute","truth-loopback");
        auto exact=runProvider("把第2个视频静音",before,{{"reply","已将第2段静音。"},{"commands",QJsonArray{
            QJsonObject{{"type","volume"},{"clipId","C2"},{"volume",0}}}}});
        const auto muteRows=db.get("documents",before["id"].toString())["clips"].toArray();
        if(exact["status"]!="completed")std::cerr<<QString::fromUtf8(QJsonDocument(QJsonObject{{"status",exact["status"]},{"error",exact["error"]},{"commands",exact["commands"]},{"phase",exact["phase"]}}).toJson(QJsonDocument::Compact)).toStdString()<<"\n";
        require(exact["status"]=="completed"&&muteRows.at(1).toObject()["volume"]==0&&
            muteRows.at(0)==before["clips"].toArray().at(0)&&muteRows.at(2)==before["clips"].toArray().at(2),"legitimate existing simple mute regressed");
        before=fresh("explicit creation remains supported","truth-loopback");
        auto added=runProvider("在第2个视频添加一条字幕「新说明」",before,{{"reply","已添加字幕。"},{"commands",QJsonArray{
            QJsonObject{{"type","subtitle"},{"text","新说明"},{"startMs",4000},{"durationMs",1000}}}}});
        require(added["status"]=="completed"&&db.get("documents",before["id"].toString())["clips"].toArray().size()==before["clips"].toArray().size()+1,
            "explicit legitimate new-caption request regressed");
        before=fresh("query through API","truth-loopback");
        auto answer=runProvider("我可以把第三段声音关掉吗？请告诉我方法。",before,{{"reply","选择片段，在音量设置中调至0。"},{"commands",QJsonArray{}}});
        require(answer["status"]=="completed"&&db.get("documents",before["id"].toString())["clips"]==before["clips"],"read-only API question demanded a write");
        std::cout<<"verified "<<zero<<" zero-write action statuses, 4 local queries, API empty/partial/query\n";
        return 0;
    }catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}
}
