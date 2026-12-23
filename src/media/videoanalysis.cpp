#include "videoanalysis.h"
#include "audiotiming.h"
#include "core/analysisinput.h"
#include "core/diagnostics.h"
#include "core/videochannel.h"
#include <QCoreApplication>
#include <QHttpMultiPart>
#include <QJsonDocument>
#include <QNetworkReply>
#include <QRegularExpression>
#ifdef Q_OS_UNIX
#include <signal.h>
#else
#include <windows.h>
#endif

namespace VideoAnalysis {
namespace {
QByteArray json(const QJsonObject &obj) { return QJsonDocument(obj).toJson(QJsonDocument::Compact); }
QString quoted(const QString &value) {
    auto bytes = QJsonDocument(QJsonArray{value}).toJson(QJsonDocument::Compact);
    return QString::fromUtf8(bytes.mid(1,bytes.size()-2));
}
QNetworkRequest openAI(const QJsonObject &connection, const QString &path) {
    QNetworkRequest req(QUrl("https://api.openai.com/v1/" + path));
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    req.setRawHeader("Authorization", "Bearer " + connection.value("apiKey").toString().toUtf8());
    return req;
}
bool unsupportedVideo(int status, const QJsonObject &error) {
    if (status==413 || status==415) return true;
    if (status!=400 && status!=404 && status!=422) return false;
    const auto code = error.value("code").toString();
    if (code=="unsupported_video" || code=="invalid_video_format" || code=="unsupported_file_type") return true;
    if (!code.isEmpty() && code!="unsupported_parameter" && code!="unsupported_value" &&
        code!="invalid_value" && code!="invalid_request_error") return false;
    const auto message = error.value("message").toString().toLower();
    return (message.contains("video_read") || message.contains("input_video_reference")) &&
        (message.contains("unsupported") || message.contains("not supported") ||
         message.contains("not available") || message.contains("unknown tool"));
}
QStringList videoArgs(const QString &dir) {
    QStringList args{"exec","--ignore-user-config","--strict-config","--ephemeral","--skip-git-repo-check",
                     "--json","-C",dir,"-m",VideoChannel::model};
    for (const QString &setting : QStringList{
        "approval_policy=\"never\"", "default_permissions=\"clip\"",
        "permissions.clip.filesystem={\":workspace_roots\"=\"read\"}",
        "model_instructions_file="+quoted(dir + "/instructions.txt"),
        "web_search=\"disabled\"", "project_doc_max_bytes=0", "skills.include_instructions=false",
        "agents.enabled=false", "include_environment_context=false", "tools.update_plan.enabled=false",
        "features.apps=true", "apps._default.enabled=false",
        "apps.connector_openai_video_tool.enabled=true",
        "apps.connector_openai_video_tool.default_tools_enabled=false",
        "apps.connector_openai_video_tool.tools={\"video_understanding.get_metadata\"={enabled=true},"
        "\"video_understanding.video_view\"={enabled=true}}"})
        args << "-c" << setting;
    for (const QString &feature : QStringList{"shell_tool","unified_exec","plugins","multi_agent","multi_agent_v2",
            "hooks","memories","browser_use","computer_use","view_image","image_generation","skill_search",
            "tool_suggest","sleep_tool"})
        args << "-c" << "features."+feature+"=false";
    return args << "--" << "-";
}
}

Task::Task(QObject *parent, QJsonObject request, QString helper, Current current, Stage stage,
           Done done, QNetworkAccessManager *transport)
    : QObject(parent), request(request), connection(request.value("connection").toObject()),
      helper(helper), route(VideoChannel::route(connection)), current(std::move(current)),
      stage(std::move(stage)), done(std::move(done)), http(transport ? transport : new QNetworkAccessManager(this)) {
    deadline.setSingleShot(true);
    connect(&deadline,&QTimer::timeout,this,[this] {
        if (child && child->arguments().contains("app-server")) {
            finish("codex_default_unknown",{},true);
            return;
        }
        finish("video_timeout","视频理解超时，请检查连接后重试。");
    });
}
Task::~Task() { stopChild(); }

bool Task::live() {
    if (!done) return false;
    if (current()) return true;
    finish("source_changed","素材、剪辑范围或模型连接已变化，视频分析已停止。");
    return false;
}
void Task::stopChild() {
    if (!child) return;
    child->disconnect(this);
    if (child->state() != QProcess::NotRunning) {
#ifdef Q_OS_UNIX
        if (child->processId() > 0) ::kill(-pid_t(child->processId()),SIGKILL);
#endif
        child->kill();
        // Reap the terminated CLI before releasing its temporary directory.
        child->waitForFinished(300);
    }
    child->deleteLater();
    child = nullptr;
}
void Task::cancel() {
    if (!done) return;
    done = {};
    deadline.stop();
    stopChild();
    if (pending) {
        pending->disconnect(this);
        pending->abort();
        pending->deleteLater();
        pending = nullptr;
    }
    cleanup();
    deleteLater();
}
void Task::finish(QString reason, QString message, bool fallback) {
    if (!done) return;
    auto callback = done;
    result.reason = reason;
    result.error = message;
    result.fallback = fallback && index == 0;
    if (fallback && index > 0)
        result.error = "部分视频已经识别，后续片段未能完成，已停止本次分析。";
    cancel();
    callback(result);
}

void Task::process(const QString &program, const QStringList &args, const QByteArray &input, int timeout,
                   std::function<void(QByteArray,int)> finished, bool isCodex) {
    if (!live()) return;
    auto *p = new QProcess(this);
    child = p;
    p->setWorkingDirectory(QDir(temp.path()).canonicalPath());
    p->setStandardErrorFile(QProcess::nullDevice());
    auto env = QProcessEnvironment::systemEnvironment();
    for (const auto &key : env.keys()) {
        if (key.endsWith("_API_KEY") || key.startsWith("OPENAI_") || key == "GOOGLE_APPLICATION_CREDENTIALS" ||
            key == "FFREPORT" || key.startsWith("ANTCUT_INTERNAL_")) env.remove(key);
    }
    if (isCodex) env.insert("PATH",runtime.value("searchPath").toString());
    p->setProcessEnvironment(env);
#ifdef Q_OS_UNIX
    p->setUnixProcessParameters(QProcess::UnixProcessFlag::CreateNewSession);
#else
    // An npm launcher may spawn the actual CLI. Cancel the complete tree.
    if (isCodex) {
        connect(p,&QProcess::started,this,[this,p] {
            HANDLE job = CreateJobObjectW(nullptr,nullptr);
            JOBOBJECT_EXTENDED_LIMIT_INFORMATION info{};
            info.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
            HANDLE process = OpenProcess(PROCESS_SET_QUOTA | PROCESS_TERMINATE,FALSE,DWORD(p->processId()));
            const bool ok = job && process && SetInformationJobObject(job,JobObjectExtendedLimitInformation,&info,sizeof(info))
                && AssignProcessToJobObject(job,process);
            if (process) CloseHandle(process);
            if (job) connect(p,&QObject::destroyed,[job]{ CloseHandle(job); });
            if (!ok) finish("codex_supervision_failed","无法启动可取消的 Codex 视频分析。",true);
        });
    }
#endif
    const bool probe = isCodex && args.contains("app-server");
    connect(p,&QProcess::started,this,[this,p,input,probe]{
        if (!live()) return;
        if (!input.isEmpty()) p->write(input);
        if (!probe) p->closeWriteChannel();
    });
    connect(p,&QProcess::errorOccurred,this,[this,isCodex](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart)
            finish(isCodex?"codex_unavailable":"video_helper_missing","视频分析组件未能启动。",true);
    });
    connect(p,&QProcess::readyReadStandardOutput,this,[this,p,probe,isCodex] {
        if (p->bytesAvailable() > 96*1024*1024) {
            finish("video_reply_too_large","视频理解返回的数据过大。");
            return;
        }
        if (!isCodex) return;
        while (p->canReadLine()) {
            const auto event = QJsonDocument::fromJson(p->readLine()).object();
            if (!probe) {
                // video_view events include image bytes. Discard each event
                // as soon as its receipt is checked, even on long clips.
                videoReply.read(event);
                if (!videoReply.error.isEmpty()) {
                    finish(videoReply.error,"Codex 视频请求失败或操作与本次素材不符，已丢弃结果。");
                    return;
                }
                continue;
            }
            if (event.value("id") != 2) continue;
            QString selected;
            for (auto entry : event.value("result").toObject().value("data").toArray()) {
                const auto row = entry.toObject();
                if (row.value("isDefault").toBool()) selected = row.value("model").toString();
            }
            stopChild();
            if (selected != VideoChannel::model)
                finish("codex_default_not_video",{},true);
            else prepare();
            return;
        }
    });
    connect(p,&QProcess::finished,this,[this,p,finished](int exitCode,QProcess::ExitStatus status) {
        child = nullptr;
        p->deleteLater();
        deadline.stop();
        if (live()) finished(p->readAllStandardOutput(),status == QProcess::NormalExit ? exitCode : -1);
    });
    deadline.start(timeout);
    p->start(program,args);
}

void Task::start() {
    if (!live()) return;
    chunks = windows(request.value("sourceRanges").toArray(),request.value("durationMs").toInteger());
    sound = request.value("videoSound").toBool() && request.value("sourceStudy").toBool();
    if (route.isEmpty() || request.value("assetKind") != "video" || chunks.isEmpty() ||
        !QFileInfo(request.value("path").toString()).isFile()) {
        finish("invalid_video_scope","视频素材或源时间范围无效。"); return;
    }
    if (!temp.isValid()) { finish("video_temp_failed","无法准备临时视频。",true); return; }
    if (route.startsWith("codex")) { findCodex(); return; }
    const auto key = connection.value("apiKey").toString();
    if (key.trimmed().isEmpty() || key.contains('\n') || key.contains('\r')) {
        finish("video_missing_key","请在模型连接中填写 OpenAI API Key。"); return;
    }
    prepare();
}

void Task::findCodex() {
    if (stage) stage("video-check");
    const QJsonObject config{{"kind","codex"},{"cliPath",connection.value("cliPath")}};
    process(helper,{},json({{"op","codexRuntime"},{"connection",config}}),12000,[this](QByteArray out,int code){
        runtime = QJsonDocument::fromJson(out).object();
        const auto program = runtime.value("cliPath").toString();
        if (code || !QFileInfo(program).isExecutable()) {
            finish("codex_unavailable","找不到 Codex 运行时。",true); return;
        }
        if (route == "codex_video") { prepare(); return; }
        // exec's JSONL start event does not identify the default model. Ask
        // the official catalog without starting a turn or sending any media.
        auto args = runtime.value("prefixArgs").toVariant().toStringList();
        args << "app-server" << "--stdio" << "--disable" << "apps" << "--disable" << "plugins"
             << "--disable" << "hooks" << "-c" << "mcp_servers={}" << "-c" << "model_provider=\"openai\"";
        const QByteArray input = R"({"method":"initialize","params":{"clientInfo":{"name":"antcut","version":"1"}},"id":1}
{"method":"initialized","params":{}}
{"method":"model/list","params":{},"id":2}
)";
        process(program,args,input,20000,[this](QByteArray,int){finish("codex_default_unknown",{},true);},true);
    });
}

void Task::prepare() {
    if (!live()) return;
    const auto w = chunks.at(index);
    if (stage) stage(QString("video-prepare:%1:%2").arg(index+1).arg(chunks.size()));
    const auto ffmpeg = AudioTiming::executable("ffmpeg");
    if (ffmpeg.isEmpty()) { finish("video_encoder_missing","找不到视频编码器。",true); return; }
    // Always re-encode the exact half-open window. Stream-copying a GOP can
    // retain discarded footage, other tracks, chapters and identifying tags.
    const auto seconds=[](qint64 ms){return QString::number(ms/1000.,'f',3);};
    QStringList args{"-nostdin","-v","error","-y","-protocol_whitelist","file,pipe",
        "-ss",seconds(w.start),"-i",request.value("path").toString(),"-t",seconds(w.end-w.start),
        "-map","0:V:0","-map_metadata","-1","-map_chapters","-1","-sn","-dn",
        "-vf","scale=w='min(1280,iw)':h='min(1280,ih)':force_original_aspect_ratio=decrease:force_divisible_by=2:reset_sar=1",
        "-pix_fmt","yuv420p","-fps_mode","passthrough","-c:v"};
#ifdef Q_OS_MACOS
    args << "h264_videotoolbox" << "-allow_sw" << "1";
#else
    args << "libopenh264";
#endif
    args << "-b:v" << "3M";
    if (sound) args << "-map" << "0:a:0?" << "-c:a" << "aac" << "-b:a" << "96k" << "-ac" << "1";
    else args << "-an";
    const auto clip = temp.filePath("clip.mp4");
    args << "-movflags" << "+faststart" << clip;
    process(ffmpeg,args,{},180000,[this,clip](QByteArray,int code){
        const auto size = QFileInfo(clip).size();
        if (code || size <= 500 || size > 96*1024*1024) {
            finish("video_encode_failed","无法生成本次范围的视频。",true); return;
        }
        if (route == "openai_video") upload();
        else codex();
    });
}

void Task::codex() {
    const auto dir = QDir(temp.path()).canonicalPath();
    const auto clip = dir + "/clip.mp4";
    const auto w = chunks.at(index);
    const auto policy = QStringLiteral("只允许调用 video_understanding.get_metadata 读取指定的 clip.mp4，再用返回的 source_ref 调用 video_understanding.video_view。"
        "必须读取画面，不能只读元数据。禁止执行命令、浏览其他文件或使用其他应用。工具不可用时仅输出 {}。") +
        instructions(w.end-w.start,sound,request.value("videoQuality").toString());
    QFile file(dir+"/instructions.txt");
    const auto bytes = policy.toUtf8();
    if (!file.open(QIODevice::WriteOnly|QIODevice::Truncate) || file.write(bytes) != bytes.size()) {
        finish("video_temp_failed","无法准备 Codex 视频分析。",true); return;
    }
    file.close();
    if (stage) stage("video-codex");
    videoReply = {};
    videoReply.clip = clip;
    auto args = runtime.value("prefixArgs").toVariant().toStringList() + videoArgs(dir);
    process(runtime.value("cliPath").toString(),args,("请用 Video Understanding 查看 "+clip+"，按要求返回 JSON。").toUtf8(),
            300000,[this](QByteArray out,int code) {
        auto &reply=videoReply;
        if (!out.trimmed().isEmpty()) reply.read(QJsonDocument::fromJson(out).object());
        if (reply.completed) charge(reply.usage);
        if (!reply.error.isEmpty()) {
            finish(reply.error,"Codex 视频请求失败或操作与本次素材不符，已丢弃结果。"); return;
        }
        if (code || !reply.completed) {
            finish("codex_video_unavailable","Codex 视频工具未能完成请求。",!reply.viewed); return;
        }
        if (!reply.viewed) { finish("codex_video_not_read","Codex 没有返回视频画面。",true); return; }
        accept(reply.answer);
    },true);
}

void Task::watch(QNetworkReply *reply, std::function<void(QJsonObject)> success) {
    pending = reply;
    deadline.start(300000);
    connect(reply,&QNetworkReply::readyRead,this,[this,reply]{
        if (reply->bytesAvailable() > 64*1024*1024) finish("video_reply_too_large","视频理解返回的数据过大。");
    });
    connect(reply,&QNetworkReply::finished,this,[this,reply,success] {
        reply->deleteLater();
        pending = nullptr;
        deadline.stop();
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (reply->error() != QNetworkReply::NoError || status < 200 || status >= 300) {
            // Never re-submit to another endpoint on auth, policy, quota or
            // uncertain transport failures. The image fallback uses the same model.
            const bool unsupported = unsupportedVideo(status,QJsonDocument::fromJson(reply->readAll()).object().value("error").toObject());
            finish(status ? QString("http_%1").arg(status) : "video_network_error",
                   status ? QString("OpenAI 视频请求失败（HTTP %1），请检查连接和模型权限。").arg(status)
                          : QStringLiteral("未能完成 OpenAI 视频请求，请检查网络。"), unsupported);
            return;
        }
        success(QJsonDocument::fromJson(reply->readAll()).object());
    });
}

void Task::upload() {
    if (stage) stage("video-upload");
    if (!live()) return;
    auto *form = new QHttpMultiPart(QHttpMultiPart::FormDataType);
    for (const auto &[name,value] : QList<QPair<QByteArray,QByteArray>>{
        {"purpose","user_data"},{"expires_after[anchor]","created_at"},{"expires_after[seconds]","3600"}}) {
        QHttpPart field;
        field.setRawHeader("Content-Disposition","form-data; name=\""+name+"\"");
        field.setBody(value);
        form->append(field);
    }
    auto *file = new QFile(temp.filePath("clip.mp4"),form);
    if (!file->open(QIODevice::ReadOnly)) {
        delete form;
        finish("video_temp_failed","临时视频不可读。",true); return;
    }
    QHttpPart video;
    video.setRawHeader("Content-Disposition","form-data; name=\"file\"; filename=\"clip.mp4\"");
    video.setRawHeader("Content-Type","video/mp4");
    video.setBodyDevice(file);
    form->append(video);
    auto *reply = http->post(openAI(connection,"files"),form);
    form->setParent(reply);
    watch(reply,[this](QJsonObject response) {
        static const QRegularExpression id(R"(\Afile[-_][a-zA-Z0-9_-]{1,200}\z)");
        const auto value = response.value("id").toString();
        if (!id.match(value).hasMatch()) {
            finish("video_upload_invalid","OpenAI 未确认视频上传。"); return;
        }
        fileId = value;
        analyze();
    });
}

void Task::analyze() {
    if (stage) stage("video-openai");
    if (!live()) return;
    auto req = openAI(connection,"responses");
    req.setHeader(QNetworkRequest::ContentTypeHeader,"application/json");
    const auto w = chunks.at(index);
    const auto payload = responseBody(fileId,w.end-w.start,sound,request.value("videoQuality").toString());
    watch(http->post(req,json(payload)),[this,w](QJsonObject response) {
        const auto u = response.value("usage").toObject();
        charge({{"input_tokens",u.value("input_tokens")},{"output_tokens",u.value("output_tokens")},
                {"cached_input_tokens",u.value("input_tokens_details").toObject().value("cached_tokens")}});
        const auto answer = hostedAnswer(response,fileId,w.end-w.start);
        cleanup();
        if (response.value("status") != "completed" || !response.value("error").toObject().isEmpty()) {
            finish("video_incomplete","OpenAI 未完成视频分析，请稍后重试。"); return;
        }
        for (auto item : response.value("output").toArray())
            for (auto part : item.toObject().value("content").toArray())
                if (part.toObject().value("type")=="refusal") {
                    finish("video_refused","OpenAI 拒绝了本次视频分析请求。"); return;
                }
        if (answer.isEmpty()) { finish("video_not_read","未能核实 OpenAI 视频读取结果。",true); return; }
        accept(answer);
    });
}

void Task::cleanup() {
    if (fileId.isEmpty()) return;
    // Let deletion finish independently even if this job is cancelled.
    // The upload also expires if the network or application exits first.
    auto *manager = http;
    const bool own = http->parent()==this;
    if (own) manager = new QNetworkAccessManager(QCoreApplication::instance());
    auto req = openAI(connection,"files/"+fileId);
    fileId.clear();
    req.setTransferTimeout(15000);
    auto *reply = manager->deleteResource(req);
    const auto job = Diagnostics::id(connection.value("sessionId"));
    connect(reply,&QNetworkReply::finished,manager,[manager,reply,own,job] {
        const bool ok = (reply->error()==QNetworkReply::NoError &&
            QJsonDocument::fromJson(reply->readAll()).object().value("deleted").toBool()) ||
            reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt()==404;
        Diagnostics::record("analysis.video_cleanup",{{"jobId",job},{"result",ok?"deleted":"expires"},
            {"reason",ok?"":"delete_unconfirmed"}},ok?Diagnostics::Level::Info:Diagnostics::Level::Warning);
        reply->deleteLater();
        if (own) manager->deleteLater();
    });
}

void Task::charge(const QJsonObject &usage) {
    auto &total = result.usage;
    total["provider"] = connection.value("kind");
    total["model"] = VideoChannel::model;
    total["remoteRequests"] = total.value("remoteRequests").toInt()+1;
    const auto sum = [&](const QString &key, const QString &field) {
        total[key] = total.value(key).toInteger()+qBound(0LL,usage.value(field).toInteger(),10000000LL);
    };
    sum("input","input_tokens"); sum("output","output_tokens"); sum("cached","cached_input_tokens");
}

void Task::accept(const QString &answer) {
    if (!live()) return;
    const auto rows = observations(answer,chunks.at(index));
    if (rows.isEmpty()) { finish("video_timing_invalid","视频理解未返回完整、连续的时间段。",true); return; }
    for (auto row : rows) segments.append(row);
    QFile::remove(temp.filePath("clip.mp4"));
    if (++index < chunks.size()) { prepare(); return; }
    const QFileInfo source(request.value("path").toString());
    result.analysis = {{"source",route=="openai_video"?"OpenAI · video_read":"Codex · video_view"},
        {"videoRoute",route=="openai_video"?"openai_video":"codex_video"},{"segments",segments},
        {"fileName",source.fileName()},{"title",source.completeBaseName()},{"sourceKey",request.value("sourceKey")},
        {"durationMs",request.value("durationMs")},{"videoSound",sound},{"hasAudio",request.value("videoHasAudio")}};
    finish();
}
} // namespace VideoAnalysis
