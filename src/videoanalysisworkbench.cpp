#include "studio.h"
#include "core/analysisinput.h"
#include "core/diagnostics.h"
#include "core/videochannel.h"
#include "media/videoanalysis.h"
#include "projectroute.h"
#include "providerwholescope.h"

QString Studio::videoRoute(const QString &kind, const QString &endpoint, const QString &model) const {
    return VideoChannel::route({{"kind",kind},{"endpoint",endpoint},{"model",model}});
}

void Studio::launchVideoTask(const QString &key, QJsonObject request, std::function<bool()> authorized,
                             std::function<void(QJsonObject,QString)> done, std::function<void(const QString &)> onStage) {
    const auto job = db.get("jobs", key);
    const auto project = job.value("projectId").toString();
    const auto asset = job.value("analysisAssetId").toString();
    const auto connection = request.value("connection").toObject();
    const auto cid = connection.value("id").toString();
    const auto route = VideoChannel::route(connection);
    const auto epoch = epochs.value(key);
    const auto current = [this,key,project,asset,request,connection,cid,epoch,authorized]{
        try {
            if (shuttingDown || !activeJobs.contains(key) || epochs.value(key)!=epoch || !authorized()) return false;
            const auto live = db.get("jobs",key);
            if (live.value("status")!="running" || live.value("stage")!="analyze" ||
                live.value("projectId")!=project || live.value("analysisAssetId")!=asset ||
                live.value("connectionId")!=cid || live.value("filmReplan").toBool() || !ProjectRoute::jobValid(db,live)) return false;
            auto registered = connectionConfig(cid);
            if (live.contains("requestedModel")) registered["model"]=live.value("requestedModel");
            for (const auto field : {"kind","endpoint","model","apiKey","cliPath"})
                if (registered.value(field).toString()!=connection.value(field).toString()) return false;
            const auto doc = db.get("documents",project);
            if (doc.value("revision")!=request.value("videoRevision") ||
                analysisFileSignature(request.value("path").toString())!=request.value("videoSignature")) return false;
            const auto assets = doc.value("assets").toArray();
            const int at = indexOfId(assets,asset);
            if (at<0 || assets.at(at).toObject().value("path")!=request.value("path") ||
                assets.at(at).toObject().value("durationMs")!=request.value("durationMs")) return false;
            const auto ranges = ProviderWholeScope::pending(live)
                ? ProviderWholeScope::nativeRequired(ProviderWholeScope::current(db,live,doc),live,doc)
                : requiredVideoRanges(live,doc);
            return ranges.value(asset)==request.value("sourceRanges");
        } catch (...) { return false; }
    };
    const QJsonObject fields{{"jobId",Diagnostics::id(key)},{"projectId",Diagnostics::id(project)},
        {"assetId",Diagnostics::id(asset)},{"route",route},{"ranges",request.value("sourceRanges").toArray().size()},
        {"sound",request.value("videoSound")}};
    const auto record = [fields](const QString &outcome, const QString &reason={}, int count=0) {
        auto event=fields;
        event["result"]=outcome;
        event["scenes"]=count;
        if (!reason.isEmpty()) event["reason"]=reason;
        Diagnostics::record("analysis.video",event,reason.isEmpty()?Diagnostics::Level::Info:Diagnostics::Level::Warning);
    };
    auto complete = [this,key,epoch,request,job,current,record,done,onStage](VideoAnalysis::Result result) mutable {
        videoTasks.remove(key);
        if (shuttingDown || epochs.value(key)!=epoch || !activeJobs.contains(key)) return;
        try {
            QJsonObject reply{{"usage",result.usage},{"cached",false}};
            if (!current()) {
                record("failed","source_changed");
                done(reply,"原片、项目或模型连接已变化，视频结果未采用。");
                return;
            }
            for (const auto field : {"videoSound","videoHasAudio","videoQuality","videoSignature","videoRevision"})
                request.remove(field);
            if (result.fallback) {
                record("fallback",result.reason);
                if (!result.usage.isEmpty()) logUsage(reply,job,"analysis");
                if (result.reason=="codex_video_not_read" || result.reason=="codex_default_not_video" ||
                    result.reason=="codex_default_unknown" || result.reason=="codex_video_unavailable" ||
                    result.reason=="http_415") {
                    auto live = db.get("jobs",key);
                    live["videoUnavailable"]=true;
                    updateJob(live);
                }
                if (onStage) onStage("video-fallback");
                if (!current()) { done({},"剪辑范围已变化，未发送图片。"); return; }
                launchWorker(key,request,[done](QJsonObject r,QString error){
                    r["usedFrameFallback"]=true;
                    done(r,error);
                },onStage);
                return;
            }
            if (!result.error.isEmpty()) {
                record("failed",result.reason);
                done(reply,result.error); return;
            }
            const auto segments = result.analysis.value("segments").toArray();
            reply["analysis"]=result.analysis;
            if (!request.contains("nativeVisualEvidenceVersion")) {
                record("completed",{},segments.size());
                done(reply,{}); return;
            }
            // Whole-source review requires independent local tone and OCR.
            // Sample each actual scene locally, never upload those stills.
            QJsonArray samples;
            for (auto value : segments) {
                const auto scene=value.toObject();
                samples.append(QJsonObject{{"startMs",scene.value("startMs")},{"endMs",scene.value("endMs")},
                    {"sampleMs",scene.value("sampleMs")}});
            }
            auto sampling = request.value("sampling").toObject();
            sampling["samples"]=samples;
            request["sampling"]=sampling;
            request["measureVideoScenes"]=true;
            if (onStage) onStage("video-local");
            if (!current()) { done({},"剪辑范围已变化，未核对画面。"); return; }
            launchWorker(key,request,[done,reply,current,record](QJsonObject local,QString error) mutable {
                auto data=reply.value("analysis").toObject();
                if (!current() || !error.isEmpty() || !VideoAnalysis::attachMeasurements(data,local.value("analysis").toObject())) {
                    record("failed","video_measurement_invalid");
                    done({{"usage",reply.value("usage")}},"未能核对原片镜头的本机画面，请重试。");
                    return;
                }
                reply["analysis"]=data;
                record("completed",{},data.value("segments").toArray().size());
                done(reply,{});
            });
        } catch (const std::exception &e) {
            record("failed","video_worker_failed");
            if (activeJobs.contains(key)) failJob(key,QString::fromUtf8(e.what()));
        }
    };
    auto *task = new VideoAnalysis::Task(this,request,helperPath(),current,onStage,complete);
    videoTasks.insert(key,[task,record]{ record("cancelled","cancelled"); task->cancel(); });
    record("started");
    task->start();
}
