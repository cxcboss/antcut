// Native Studio, real helper process and isolated generated media. Exact
// metadata edits/help/export must not require picture understanding; a
// content-dependent question MUST retain genuine source evidence.
#define main original_metadata_chat_main
#include "chat_routing.cpp"
#undef main
#include "core/sourceanalysis.h"
#include <iostream>

namespace {
QJsonObject terminalJob(Store &db,const QString &pid,const QString &prompt) {
    for (const auto &entry:db.list("jobs")) {
        const auto j=entry.toObject();
        if (j["projectId"]==pid && j["prompt"]==prompt &&
            QStringList{"completed","awaiting_input","failed","cancelled","paused"}.contains(j["status"].toString())) return j;
    }
    return {};
}
QJsonObject waitJob(Studio &studio,Store &db,const QString &pid,const QString &prompt) {
    QJsonObject result;awaitCondition(studio,[&]{result=terminalJob(db,pid,prompt);return !result.isEmpty();});
    require(result["status"]=="completed",prompt+QStringLiteral(": ")+result["error"].toString());
    return result;
}
}
int main(int argc,char **argv) {
    QGuiApplication app(argc,argv);app.setQuitOnLastWindowClosed(false);
    qputenv("ANTCUT_TYPED_INTENT_ENABLE","0");qunsetenv("ANTCUT_STRUCTURED_INTENT_ENABLE");
    try {
        QTemporaryDir scratch;require(scratch.isValid(),"isolated fixture missing");
        QStringList paths;QVariantList urls;
#ifdef Q_OS_WIN
        constexpr auto encoder="libopenh264";
#else
        constexpr auto encoder="libx264";
#endif
        const QStringList colors{"red","blue","green"};
        for(int i=0;i<colors.size();++i) {
            const auto path=scratch.filePath(QString("metadata-%1.mp4").arg(i));
            require(QProcess::execute("ffmpeg",{"-nostdin","-v","error","-f","lavfi","-i",
                QString("color=%1:s=160x90:r=25:d=2").arg(colors[i]),"-f","lavfi","-i",
                QString("sine=frequency=%1:sample_rate=48000:duration=2").arg(330+110*i),"-c:v",encoder,"-c:a","aac","-t","2",path})==0,
                "synthetic video fixture generation failed");
            paths.append(path);urls.append(QUrl::fromLocalFile(path));
        }
        const bool metadataOnly=app.arguments().contains("--metadata-only");
        const bool contentOnly=app.arguments().contains("--content-only");
        if (!contentOnly) {
            const auto root=scratch.filePath("metadata");MediaEngine media;Studio studio(root,&media);Store db(root);Endpoint ep;
            studio.newProject("确定范围");const auto pid=studio.projectId();
            studio.importUrls(urls);awaitCondition(studio,[&]{return studio.timelineClips().size()==3;});
            const auto original=db.get("documents",pid);
            for(const auto &query:QStringList{"怎么删除第2个视频？","怎么把第二个视频开头剪去半秒？先告诉我做法。","第二条原声不用静音。"}) {
                require(studio.send(query),studio.error());const auto job=waitJob(studio,db,pid,query);
                require(job["analysis"].toArray().isEmpty() && db.get("documents",pid)==original,"metadata guidance scanned or altered draft");
                if(query.startsWith("怎么"))
                    require(job["reply"].toString().contains(query.contains("删除")?"Delete":"修剪"),"operation advice lacks actual editor instructions");
            }
            require(studio.saveConnection({{"id","local-fixture"},{"name","isolated plan"},{"kind","api"},{"model","model-alpha"},
                 {"vision",false},{"endpoint",ep.url()}}),studio.error());
            studio.setActiveConnectionId("local-fixture");const auto prompt=QStringLiteral("把第2个视频静音");
            require(studio.send(prompt),studio.error());awaitCondition(studio,[&]{return ep.pending!=nullptr;});
            require(ep.imageCount==0 && ep.lastPlan["analysis"].toArray().isEmpty(),"explicit volume requested frames");
            ep.answer(0,0,R"({"reply":"精确静音","commands":[{"type":"volume","clipId":"C2","volume":0}]})");
            const auto muted=waitJob(studio,db,pid,prompt),after=db.get("documents",pid);
            const auto beforeRows=original["clips"].toArray(),afterRows=after["clips"].toArray();
            require(muted["analysis"].toArray().isEmpty()&&afterRows.size()==beforeRows.size()&&afterRows.at(0)==beforeRows.at(0)&&
                afterRows.at(2)==beforeRows.at(2)&&afterRows.at(1).toObject()["volume"]==QJsonValue(0),"metadata volume wrong source/target");
            studio.setOutputDirectory(scratch.path());const auto request=QStringLiteral("只导出成片，不要修改时间线");
            require(studio.send(request),studio.error());awaitCondition(studio,[&]{return ep.pending!=nullptr;});
            require(ep.imageCount==0&&ep.lastPlan["analysis"].toArray().isEmpty(),"pure export requested frames");
            ep.answer(0,0,R"({"reply":"导出草稿","commands":[{"type":"export"}]})");
            const auto exported=waitJob(studio,db,pid,request);const auto path=exported["outputPath"].toString();
            require(exported["analysis"].toArray().isEmpty()&&db.get("documents",pid)==after&&
                QFileInfo(path).size()>100&&MediaEngine::probe(path)["durationMs"].toInteger()>0,"pure export changed draft or did not render");
            std::cerr<<"METADATA_ACTUAL_READONLY_SCOPED_EXPORT_NO_ANALYSIS\n";
        }
        if (!metadataOnly) {
            const auto root=scratch.filePath("content");MediaEngine media;Studio studio(root,&media);Store db(root);
            studio.newProject("内容判断");const auto pid=studio.projectId();studio.importUrls(urls);
            awaitCondition(studio,[&]{return studio.timelineClips().size()==3;});
            const auto original=db.get("documents",pid);const auto query=QStringLiteral("剪掉第2段会不会损失必要信息？");
            require(studio.send(query),studio.error());
            QJsonObject job;
            awaitCondition(studio,[&]{job=terminalJob(db,pid,query);return !job.isEmpty()&&!studio.busy();});
            // Local observations cannot establish the user's retention criteria.
            require(job["status"]=="awaiting_input" && job["localReadEvidenceAnswer"].toBool() &&
                job["reply"].toString().contains("必须保留哪些信息") && job["commands"].toArray().isEmpty(),
                "expected a scoped clarification without editing");
            const auto observed=job["analysis"].toArray();
            require(observed.size()==1 && observed.first().toObject()["assetId"]==original["clips"].toArray().at(1).toObject()["assetId"]
                && db.get("documents",pid)==original,"content question lost genuine source evidence or altered draft");
            for (const auto &record:observed) {
                const auto ref=record.toObject()["ref"].toString();const auto data=db.get(SourceAnalysis::dataSpace,ref);
                require(!ref.isEmpty()&&!data["segments"].toArray().isEmpty(),"fresh content observation not persisted");
            }
            std::cerr<<"METADATA_CONTENT_REQUIRES_REAL_PERSISTED_OBSERVATIONS "<<observed.size()<<"\n";
        }
        return 0;
    }catch(const std::exception&e){std::cerr<<"metadata analysis flow: "<<e.what()<<"\n";return 1;}
}
