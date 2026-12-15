// Included by chat_routing.cpp: drives the shipping Studio + native AntAssistant
// transport through an isolated, loopback-only scripted endpoint. No live LLM.
#include "editrequest.h"
static bool sawInvalidIntentRegex = false;
static QtMessageHandler savedHandler = nullptr;
static void rejectInvalidIntentRegex(QtMsgType type, const QMessageLogContext &ctx, const QString &text) {
    if (text.contains("invalid QRegularExpression")) sawInvalidIntentRegex = true;
    if (savedHandler) savedHandler(type,ctx,text);
    else {
        // Qt's built-in handler is represented by a null function pointer.
        // Preserve the actual diagnostic rather than swallowing failed assertions.
        const auto line=qFormatLogMessage(type,ctx,text).toUtf8();
        std::fputs(line.constData(),stderr);std::fputc('\n',stderr);std::fflush(stderr);
    }
}
static void testRequestIntent() {
    savedHandler = qInstallMessageHandler(rejectInvalidIntentRegex);
    struct RestoreHandler { ~RestoreHandler(){qInstallMessageHandler(savedHandler);} }; const RestoreHandler restore;
    using K = EditRequest::Kind;
    const QList<QPair<QString,K>> phrasing{
        {"怎么删除第3个视频？",K::Advice},{"如何导出片段？",K::Advice},{"能否删除第3个片段？",K::Advice},
        {"第一组请用儿童解说风格剪辑这三个视频，不要导出。",K::Edit},
        {"第二组也照儿童解说剪辑，不要导出。",K::Edit},{"不要导出",K::Advice},
        {"给我删除片段的教程",K::Advice},{"查询第二个镜头的长度",K::Advice},{"我不要删除这个视频",K::Advice},
        {"只需要建议，把第2段删除是否合理？",K::Advice},{"删除第3段的操作步骤",K::Advice},
        {"把第3段剪掉还是改音乐比较好？先别动",K::Advice},{"先不执行，给个分镜方案",K::Advice},
        {"告诉我第三个视频可不可以删除",K::Advice},{"你觉得我应该删除第3段吗？",K::Advice},
        {"缩短开头，先别改字幕",K::Edit},{"不要给我方案，直接剪",K::Edit},{"帮我给第3段加个淡入，字幕不动",K::Edit},
        {"给我提几个剪辑建议",K::Advice},{"视频之前剪得太快，效果怎么样",K::Advice},
        {"如果把第3段删掉，你会怎样处理",K::Advice},{"不改时间线，给我删除第3段的方案",K::Advice},
        {"给我演示删除第3段的操作方法",K::Advice},{"把第3段删除的效果预览一下",K::Advice},
        {"请告诉我是否能删除第三段",K::Advice},{"只说一下能否删除第3段",K::Advice},
        {"我能把第3段删除吗？",K::Advice},{"删掉第3段前，先告诉我预计效果",K::Advice},
        {"能不能帮我删掉第3个视频？",K::Edit},{"帮我剪短第2段，不要删除第3段",K::Edit},
        {"你直接把视频剪成10秒，然后告诉我怎么剪的",K::Edit},{"不要先问我，直接删除第三个视频",K::Edit},
        {"把字幕改成「怎么删除视频？」",K::Edit},{"就刚才那段，开头再向后挪二百毫秒，长度不要改",K::Edit},
        {"只加一行简洁价格字幕，保留原话，不要配乐",K::Edit},{"剪给小朋友看，步骤要一眼明白",K::Edit},
        {"请告诉我删除第3个视频的步骤",K::Advice},{"给我删除片段的操作步骤",K::Advice},{"剪得再快一些",K::Edit},{"只把当前片段变成两倍速，其他不改",K::Edit}
    };
    for (const auto &c : phrasing) require(EditRequest::classify(c.first,true)==c.second,c.first);
    require(EditRequest::classify("帮我剪一下",false)==K::Edit,"empty-project edit cannot be acknowledged as informational");
    qInstallMessageHandler(savedHandler);
    require(!sawInvalidIntentRegex,"Invalid edit intent pattern");
    require(EditRequest::exportOnly("只导出成片，不要修改时间线") &&
            EditRequest::exportOnly("将现在的项目导出，但不调整任何剪辑") &&
            EditRequest::exportOnly("请给我导出当前项目，不要动草稿") && EditRequest::exportOnly("请仅导出 MP4，不改草稿") &&
            EditRequest::exportOnly("帮我导出一份成片，不修改草稿") && !EditRequest::exportOnly("先改字幕，再仅导出 MP4") &&
            !EditRequest::exportOnly("怎么导出？不要改动视频") && !EditRequest::exportOnly("不要导出"),"export scope");
    require(EditRequest::splitExportCount("把当前视频剪成两段并分别导出")==2 &&
            EditRequest::splitExportCount("把视频切成12段分别导出")==12 &&
            EditRequest::splitExportCount("先改字幕，再把当前视频剪成两段并分别导出")==0,"cut export scope");
    require(EditRequest::observation("listSources") && !EditRequest::observation("unknownFutureTool"), "只读工具集合错误");
    QTemporaryDir source;
#ifdef Q_OS_WIN
    constexpr auto encoder="libopenh264";
#else
    constexpr auto encoder="libx264";
#endif
    const auto video=source.filePath("source.mp4");
    require(QProcess::execute("ffmpeg",{"-nostdin","-v","error","-f","lavfi","-i","color=blue:s=160x90:r=25:d=2",
               "-c:v",encoder,"-pix_fmt","yuv420p",video})==0,"fixture video unavailable");
    QVariantList urls;
    for(int i=0;i<4;++i) {
        const auto path=source.filePath(QString("shot-%1.mp4").arg(i));
        require(QFile::copy(video,path),"cannot copy fixture");
        urls.append(QUrl::fromLocalFile(path));
    }
    const auto lastJob=[](Studio &s) {return s.jobs().isEmpty()?QVariantMap{}:s.jobs().first().toMap();};
    // Each fixture gets a fresh store. Never use a real project or preference.
    const auto run=[&](QString request, QString model, QString scenario) {
        QTemporaryDir sandbox;
        MediaEngine media;
        Endpoint endpoint;
        Studio s(sandbox.path(),&media);
        s.newProject("draft-write-contract");
        s.setOutputDirectory(sandbox.path());
        const bool local=model=="local";
        if (!local) {
            require(s.saveConnection({{"id","synthetic"},{"name","Local test"},{"model",model},
                  {"endpoint",scenario=="honest"?endpoint.url().section('?',0,0):endpoint.url()},{"kind","api"},{"vision",true},{"visionModel",model}}),s.error());
            s.setActiveConnectionId("synthetic");
        } else s.setActiveConnectionId("local");
        s.importUrls(urls);
        awaitCondition(s,[&]{return s.timelineClips().size()==4;});
        const auto before=s.timelineClips();
        const auto initialRevision=s.project()["revision"].toLongLong();
        s.setSelectedClipId(before.first().toMap()["id"].toString());
        require(s.send(request),s.error());
        const auto terminal=[&]{
            const auto status=lastJob(s)["status"].toString();
            return !s.busy()&&QStringList{"completed","cancelled","failed","awaiting_input"}.contains(status);
        };
        bool wasCancelled=false;
        int plans=0;
        if (!local) for(int i=0;i<20;++i) {
            try {awaitCondition(s,[&]{return endpoint.pending || terminal();});}
            catch(const std::exception&e){require(false,request+" "+scenario+" "+QString::fromUtf8(e.what()));}
            if(!endpoint.pending)break;
            if(!endpoint.lastPlan["prompt"].isString() && endpoint.imageCount>0) {
                QJsonArray descriptions,segments;
                for(int n=0;n<endpoint.imageCount;++n) {
                    descriptions.append("蓝色场记板");segments.append(QJsonObject{{"description","蓝色场记板"},{"ocr",QJsonArray{}}});
                }
                endpoint.answer(3,0,QString::fromUtf8(QJsonDocument(QJsonObject{{"descriptions",descriptions},{"segments",segments}}).toJson(QJsonDocument::Compact)));
                continue;
            }
            if(scenario=="honest"){
                require(endpoint.imageCount==0&&!endpoint.lastPlan.contains("project"),"consultation exposed media");
                endpoint.answer(3,0,R"({"version":1,"disposition":"answer","advice":"选中要调整的视频片段，在属性面板中调整速度。"})");
                continue;
            }
            if (endpoint.lastPlan["executionMode"]=="verify") {
                endpoint.answer(3,0,R"({"reply":"仅说明","commands":[],"completionCheck":{"status":"informational","summary":"未修改"}})");
                continue;
            }
            ++plans;
            if(scenario=="bad-protocol") {endpoint.answer(3,0,"[not a plan"); continue;}
            if(scenario=="server-failure") {
                auto *socket=endpoint.pending;endpoint.pending=nullptr;
                socket->write("HTTP/1.1 504 Gateway Timeout\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
                socket->disconnectFromHost();continue;
            }
            if(scenario=="cancel-before") {
                s.cancelJob(lastJob(s)["id"].toString());endpoint.pending=nullptr;wasCancelled=true;continue;
            }
            const auto trim=QJsonObject{{"type","trim"},{"clipId","C2"},{"inMs",200},{"durationMs",1000}};
            const auto rows=endpoint.lastPlan["project"].toObject()["clips"].toArray();
            QString removalRef="C3";
            if(scenario=="remove"){
                require(rows.size()==1,"removal must expose only the requested clip");
                removalRef=rows.first().toObject()["editRef"].toString();
                require(removalRef.startsWith("C")&&removalRef.size()==33,"expected opaque removal reference");
            }
            const auto del=QJsonObject{{"type","remove"},{"clipId",removalRef}};
            QJsonArray commands;
            if(scenario=="remove"||scenario=="wrong-advice") commands.append(del);
            if(scenario=="partial") {commands.append(trim);commands.append(del);}
            if(scenario=="output" && plans==1) commands.append(QJsonObject{{"type","export"}});
            if(scenario=="repair" && plans>1) commands.append(trim);
            if(scenario=="same-action") commands.append(QJsonObject{{"type","trim"},{"clipId","C2"},{"inMs",0},{"durationMs",2000}});
            const auto reply=scenario=="clarify" ? QStringLiteral("请问是缩短哪一段？")
                             : QStringLiteral("本地回放回复");
            endpoint.answer(3,0,QString::fromUtf8(QJsonDocument(QJsonObject{{"reply",reply},{"commands",commands}}).toJson(QJsonDocument::Compact)));
            if(scenario=="partial") {
                awaitCondition(s,[&]{return s.timelineClips()!=before || !s.busy();});
                require(s.timelineClips().size()==4 && s.timelineClips().at(1).toMap()["durationMs"]==1000,"partial result not observed before cancel");
                s.cancelJob(lastJob(s)["id"].toString());wasCancelled=true;
            }
        }
        awaitCondition(s,terminal);
        const auto head=lastJob(s);const auto now=s.timelineClips();
        const auto id=s.project()["id"].toString();
        Store check(sandbox.path());
        const auto doc=check.get("documents",id);
        require(doc["clips"].toArray().size()==now.size(),"persisted clip count mismatch");
        const auto label=request+" / "+scenario+" / "+head["status"].toString();
        const bool mutate=scenario=="repair" || scenario=="remove" || scenario=="partial";
        if(scenario=="output") {
            require(now==before && doc["revision"].toInteger()==initialRevision && head["status"]=="completed" &&
                    QFileInfo(head["outputPath"].toString()).size()>100 && MediaEngine::probe(head["outputPath"].toString())["durationMs"].toInteger()>0,
                    label+" export must be a real file without draft changes");
        } else if(!mutate) {
            require(now==before && doc["revision"].toInteger()==initialRevision && head["outputPath"].toString().isEmpty(),label+" changed draft");
            if(scenario=="honest"||local) require(head["status"]=="completed",label+" expected read-only answer");
            else if(scenario=="same-action"){
                require(head["status"]=="awaiting_input"&&plans==0,label+" must ask which previous clip");
            }
            else if(wasCancelled) require(head["status"]=="cancelled",label);
            else if(scenario=="clarify") {
                // A genuine concrete question is its own neutral terminal, not
                // a successful edit, a retryable error, or a background write.
                const auto persisted=check.get("jobs",head["id"].toString());
                const auto question=persisted["needsInputQuestion"].toString();
                require(head["status"]=="awaiting_input"&&!s.busy()&&persisted["phase"]=="待补充"&&
                    !question.isEmpty()&&question.contains("缩短哪一段")&&persisted["reply"]==question&&
                    persisted["error"].toString().isEmpty()&&!persisted["outcomePartial"].toBool(),
                    label+" expected genuine neutral clarification");
                int matchingQuestions=0;
                for(auto value:check.list("chat/"+id)){
                    const auto row=value.toObject();
                    matchingQuestions+=row["role"]=="assistant"&&row["text"]==question;
                }
                require(matchingQuestions==1,label+" repeated or missing clarification bubble");
            } else require(head["status"]=="failed",label+" false completed");
            if(local) require(s.messages().last().toMap()["text"].toString().contains("Delete"),label+" no actual instructions");
        } else {
            require(doc["revision"].toInteger()>initialRevision,label+" no revision");
            require(head["status"]==(wasCancelled?"cancelled":"completed"),label);
            if(scenario=="remove") {
                require(now.size()==3 && now.at(0)==before.at(0) && now.at(1)==before.at(1) &&
                        now.at(2).toMap()["id"]==before.at(3).toMap()["id"],label+" wrong target");
            } else require(now.size()==4 && now.at(1).toMap()["durationMs"]==1000 &&
                          doc["clips"].toArray().at(1).toObject()["durationMs"]==1000,label+" wrong trim");
            s.undo();
            require(s.timelineClips()==before,label+" undo did not restore timeline");
        }
    };
    run("只导出成片，不要修改时间线","fixture-local","output");
    run("请给我导出当前项目，不要动草稿","fixture-local","output");
    run("请仅导出 MP4，不改草稿","fixture-local","output");
    run("帮我导出一份成片，不修改草稿","fixture-local","output");
    run("怎么删除第3个视频？","local","honest");
    run("我不要删除这个视频","fixture-local","wrong-advice");
    run("能不能帮我删掉第3个视频？","fixture-local","remove");
    run("把第2个镜头缩短到一秒，其他轨不要动","fixture-local","repair");
    run("剪得再快一些","fixture-local","no-edit");
    run("剪得再快一些","mimo-v2.6-flash","no-edit");
    run("就刚才那段，剪得再快一些","fixture-local","same-action");
    run("怎么调整片段速度？只解释","fixture-local","honest");
    run("怎么调整片段速度？只解释","mimo-v2.6-flash","honest");
    run("剪得再快一些","fixture-local","clarify");
    run("剪得再快一些","fixture-local","bad-protocol");
    run("剪得再快一些","fixture-local","server-failure");
    run("剪得再快一些","fixture-local","cancel-before");
    run("把第2个镜头缩短到一秒，再删除第3个片段","fixture-local","partial");
}
