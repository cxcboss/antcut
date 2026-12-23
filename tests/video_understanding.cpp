#include "common.h"
#include "core/analysisinput.h"
#include "core/diagnostics.h"
#include "core/sourceanalysis.h"
#include "core/videochannel.h"
#include "media/mediaengine.h"
#include "media/videoanalysis.h"
#include "studio.h"
#include <QGuiApplication>
#include <QNetworkReply>
#include <QThread>
#include <iostream>

using namespace VideoAnalysis;
namespace {
QByteArray json(const QJsonObject &o) { return QJsonDocument(o).toJson(QJsonDocument::Compact); }
void waitFor(const std::function<bool()> &condition, int timeout=30000) {
    QElapsedTimer timer;
    timer.start();
    while (!condition()) {
        QCoreApplication::processEvents(QEventLoop::AllEvents,20);
        require(timer.elapsed()<timeout,"test timed out");
        QThread::msleep(4);
    }
}
QString scenes(int duration=2000) {
    return QString::fromUtf8(json({{"segments",QJsonArray{
        QJsonObject{{"startMs",0},{"endMs",duration/2},{"description","第一段红色"}},
        QJsonObject{{"startMs",duration/2},{"endMs",duration},{"description","第二段蓝色"}}}}}));
}
QJsonObject response(const QString &answer, const QString &call="vc1") {
    const QJsonObject read{{"type","video_read_call"},{"execution","server"},{"file_id","file-fixture"},{"call_id","vc1"}};
    const QJsonObject output{{"type","video_read_call_output"},{"call_id",call},
        {"output",QJsonObject{{"frames",QJsonArray{QJsonObject{{"timestamp_seconds",0.5}}}}}}};
    const QJsonObject msg{{"type","message"},{"role","assistant"},
        {"content",QJsonArray{QJsonObject{{"type","output_text"},{"text",answer}}}}};
    return {{"status","completed"},{"output",QJsonArray{read,output,msg}},
        {"usage",QJsonObject{{"input_tokens",13},{"output_tokens",9},{"input_tokens_details",QJsonObject{{"cached_tokens",4}}}}}};
}
QJsonArray ranges() {
    return {QJsonObject{{"startMs",500},{"endMs",1500}},QJsonObject{{"startMs",2500},{"endMs",3500}}};
}
QJsonObject api() {
    return {{"kind","api"},{"model",VideoChannel::model},{"endpoint","https://api.openai.com/v1"},
        {"apiKey","test-placeholder"},{"vision",true}};
}
void unit() {
    auto c=api();
    require(VideoChannel::route(c)=="openai_video" && officialVisionModel(c),"official API missing");
    for (const auto bad : {"https://api.openai.com.example/v1","http://api.openai.com/v1",
        "https://proxy.com@api.openai.com/v1","https://api.openai.com:1234/v1","https://api.openai.com/v1#foo",
        "https://api.openai.com/v1?foo","https://api.openai.com/relay/v1","http://127.0.0.1/v1"}) {
        c["endpoint"]=bad;
        require(VideoChannel::route(c).isEmpty(),"untrusted service admitted");
    }
    for (const auto bad : {"gpt-6.3-astra-copy","gpt-6.2-astra","gpt-6.3-mini","gpt-6.3-astra-healthcare"}) {
        c=api(); c["model"]=bad; c["visionModel"]=VideoChannel::model;
        require(VideoChannel::route(c).isEmpty(),"wrong API model");
        c["kind"]="codex";require(VideoChannel::route(c).isEmpty(),"wrong CLI model");
    }
    c=api();c["kind"]="codex";
    require(VideoChannel::route(c)=="codex_video","codex not admitted");
    c["model"]="";require(VideoChannel::route(c)=="codex_default","default detection");
    const auto clips=windows(ranges(),4000);
    require(clips.size()==2 && clips[0].end==1500 && clips[1].start==2500,"discarded interval leaked");
    require(windows(ranges(),3499).isEmpty(),"beyond end");
    const auto split=windows({QJsonObject{{"startMs",5},{"endMs",90006}}},90006);
    require(split.size()==2 && split[0].start==5 && split[0].end==split[1].start &&
        split[1].end==90006 && split[1].end-split[1].start<90000,"long clip");
    const auto rows=observations(scenes(1000),clips[1]);
    require(rows.size()==2 && rows.last().toObject()["sampleMs"]==3250,"source offset");
    for (auto bad : {scenes(999),scenes(1001),scenes(1000).replace("\"startMs\":500","\"startMs\":499"),
         scenes(1000).replace("\"startMs\":500","\"startMs\":501"),scenes(1000).replace("第一段红色",""),
         scenes(1000).replace("\"startMs\":0","\"startMs\":0.5"),scenes(1000).replace("\"segments\"","\"commands\":[],\"segments\"")})
        require(observations(bad,clips[1]).isEmpty(),"invalid scenes accepted");
    require(hostedAnswer(response(scenes()),"file-fixture",2000)==scenes(),"video tool receipt");
    require(hostedAnswer(response(scenes(),"other"),"file-fixture",2000).isEmpty(),"unmatched call");
    require(hostedAnswer(response(scenes()),"file-other",2000).isEmpty(),"unmatched file");
    CodexReply cli;
    cli.read({{"type","item.completed"},{"item",QJsonObject{{"type","command_execution"}}}});
    require(cli.error=="unexpected_tool","shell accepted");
    cli={};
    cli.read({{"type","turn.started"},{"model","gpt-6.2-astra"}});
    require(cli.error=="codex_model_mismatch","model substitution accepted");
    cli={};
    cli.read({{"type","item.completed"},{"item",QJsonObject{{"type","mcp_tool_call"},{"tool","video_understanding.video_view"},
        {"server","codex_apps"},{"arguments",QJsonObject{{"source_ref","sediment://file_other"}}}}}});
    require(cli.error=="video_reference_mismatch","unbound video accepted");
}

class Reply final : public QNetworkReply {
    QByteArray bytes;
public:
    Reply(QObject *parent,const QNetworkRequest &r,int status,QJsonObject obj,bool hang):QNetworkReply(parent),bytes(json(obj)){
        setRequest(r);setUrl(r.url());setAttribute(QNetworkRequest::HttpStatusCodeAttribute,status);
        open(QIODevice::ReadOnly|QIODevice::Unbuffered);
        if(!hang) QTimer::singleShot(0,this,[this]{setFinished(true); emit readyRead(); emit finished();});
    }
    void abort() override {setFinished(true);emit finished();}
    qint64 bytesAvailable() const override {return bytes.size()+QNetworkReply::bytesAvailable();}
    qint64 readData(char *out,qint64 n) override {
        if (bytes.isEmpty()) return -1;
        n=qMin(n,qint64(bytes.size())); memcpy(out,bytes.constData(),size_t(n)); bytes.remove(0,n); return n;
    }
};
class Transport final : public QNetworkAccessManager {
public:
    int uploads=0,reads=0,deleted=0,status=200;
    bool valid=true,hang=false,refuse=false;
    QList<QByteArray> clips;
    QNetworkReply *createRequest(Operation op,const QNetworkRequest &req,QIODevice *body) override {
        const auto url=req.url();
        valid &= url.host()=="api.openai.com" && url.scheme()=="https" &&
            req.attribute(QNetworkRequest::RedirectPolicyAttribute)==QNetworkRequest::ManualRedirectPolicy &&
            req.rawHeader("Authorization")=="Bearer test-placeholder";
        const auto raw=body?body->readAll():QByteArray{};
        if(op==PostOperation && url.path()=="/v1/files"){
            ++uploads;
            const auto start=raw.indexOf("ftyp")-4, end=raw.lastIndexOf("\r\n--");
            valid &= raw.contains("user_data") && raw.contains("expires_after[seconds]") && raw.contains("3600") &&
                raw.contains("filename=\"clip.mp4\"") && !raw.contains("private_source") && start>0 && end>start;
            if(start>0 && end>start) clips.append(raw.mid(start,end-start));
            return new Reply(this,req,200,{{"id","file-fixture"}},false);
        }
        if(op==PostOperation && url.path()=="/v1/responses") {
            ++reads;
            const auto sent=QJsonDocument::fromJson(raw).object();
            valid &= sent.value("model")==VideoChannel::model && sent.value("store")==false &&
                raw.contains("input_video_reference") && raw.contains("video_read") && raw.contains("file-fixture") &&
                raw.contains("server") && !raw.contains("input_image") && !raw.contains("test-placeholder");
            auto answer=response(scenes(1000));
            if (status==400) answer={{"error",QJsonObject{{"code","content_policy_violation"}}}};
            if (refuse) answer["output"]=QJsonArray{QJsonObject{{"type","message"},{"role","assistant"},
                {"content",QJsonArray{QJsonObject{{"type","refusal"}}}}}};
            return new Reply(this,req,status,answer,hang);
        }
        if(op==DeleteOperation && url.path()=="/v1/files/file-fixture") ++deleted;
        else valid=false;
        return new Reply(this,req,refuse?503:200,{{"deleted",!refuse}},false);
    }
};

QByteArray logEvents(const QString &dir) {
    QByteArray events;
    for (const auto &path:QDir(dir).entryList({"*.log"},QDir::Files)) {
        QFile f(QDir(dir).filePath(path));f.open(QIODevice::ReadOnly);events+=f.readAll();
    }
    return events;
}
void hosted(const QString &source,QTemporaryDir &tmp) {
    const auto dir=Diagnostics::logDirectory(tmp.filePath("api"));
    Diagnostics::Session logs(dir);
    QJsonObject payload{{"connection",api()},{"sourceRanges",ranges()},{"path",source},{"durationMs",4000},
        {"assetKind","video"},{"sourceStudy",false},{"videoSound",true}};
    require(MediaEngine::probe(source)["hasAudio"].toBool(),"missing fixture sound");
    for (const int status : {200,415,400,401,429,0}) {
        Transport test;
        test.status=status;
        test.hang=status==0;
        std::optional<Result> result;
        auto *task = new Task(&test,payload,{},[]{return true;},{},[&](Result r){result=r;},&test);
        task->start();
        waitFor([&]{return result.has_value() || (!status && test.reads);});
        if(!status) task->cancel();
        require(test.valid && test.uploads==(status==200?2:1) && test.uploads==test.reads && test.reads==test.deleted,"upload/response/delete");
        if (!status) {require(!result.has_value(),"late cancellation");continue;}
        if (status!=200) {
            require(result->fallback==(status==415) && result->analysis.isEmpty() &&
                result->reason==QString("http_%1").arg(status),"wrong fallback decision");
            continue;
        }
        const auto values = result->analysis.value("segments").toArray();
        require(values.size()==4 && values[2].toObject()["startMs"]==2500 && result->usage["input"]==26 &&
            result->usage["cached"]==8 && result->usage["remoteRequests"]==2,"incomplete usage/timing");
        for (int i=0;i<2;++i) {
            QFile f(tmp.filePath("uploaded.mp4"));
            require(f.open(QIODevice::WriteOnly|QIODevice::Truncate) && f.write(test.clips[i])>0,"upload fixture missing");f.close();
            const auto probe=MediaEngine::probe(f.fileName());
            require(qAbs(probe["durationMs"].toInteger()-1000)<50 && !probe["hasAudio"].toBool(),"wrong clip duration or audio");
            QProcess p;
            p.start("ffmpeg",{"-v","error","-i",f.fileName(),"-vf","scale=1:1","-pix_fmt","rgb24","-f","rawvideo","pipe:1"});
            require(p.waitForFinished() && !p.exitCode(),"clip unreadable");
            const auto rgb=p.readAllStandardOutput();
            require(rgb.size()>=60,"missing images");
            for(int pos=0;pos+2<rgb.size();pos+=3)require(uchar(rgb[pos+2*i])>200,"outside pixels");
        }
    }
    for (bool withSound : {true,false}) {
        Transport test;
        test.refuse=!withSound;
        payload["sourceStudy"]=true;
        payload["videoSound"]=withSound;
        payload["sourceRanges"]=QJsonArray{ranges().first()};
        std::optional<Result> result;
        auto *task=new Task(&test,payload,{},[]{return true;},{},[&](Result r){result=r;},&test);
        task->start();
        waitFor([&]{return result.has_value();});
        require(test.uploads==1 && test.deleted==1 && test.clips.size()==1 && !result->fallback,"cleanup after read");
        require(withSound ? result->analysis["videoSound"].toBool() : result->reason=="video_refused","audio or refusal");
        QFile f(tmp.filePath("sound.mp4"));
        require(f.open(QIODevice::WriteOnly|QIODevice::Truncate) && f.write(test.clips[0])>0,"sound fixture missing");
        f.close();
        require(MediaEngine::probe(f.fileName())["hasAudio"].toBool()==withSound,"muted audio sent or requested audio dropped");
        waitFor([&]{return logEvents(dir).contains(withSound?"\"result\":\"deleted\"":"delete_unconfirmed");});
    }
    const auto log=logEvents(dir);
    require(log.contains("analysis.video_cleanup") && !log.contains("file-fixture") &&
        !log.contains("private_source") && !log.contains("test-placeholder"),"sensitive cleanup logging");
}

int fakeCodex(const QStringList &args) {
    auto write=[](QJsonObject o){std::cout<<json(o).constData()<<std::endl;};
    const auto behavior=qEnvironmentVariable("ANT_TEST_VIDEO_REPLY");
    if (args.contains("app-server")) {
        write({{"id",2},{"result",QJsonObject{{"data",QJsonArray{
            QJsonObject{{"isDefault",true},{"model",behavior=="older"?QStringLiteral("gpt-6.2-astra"):VideoChannel::model}}}}}}});
        QThread::sleep(2);return 0;
    }
    QFile input;
    input.open(stdin,QIODevice::ReadOnly);
    auto text=input.readAll();
    QString answer;
    if (args.contains("features.apps=true")) {
        const auto clip=QDir::current().filePath("clip.mp4");
        if (!args.contains("apps._default.enabled=false") || !args.contains("features.shell_tool=false") ||
            !args.contains("--ignore-user-config") || !args.contains(VideoChannel::model) ||
            !text.contains(clip.toUtf8()) || QFileInfo(clip).size()<500) return 3;
        if (behavior=="slow") { QThread::sleep(30);return 3; }
        const auto tool=[&](QString name,QJsonObject params,QJsonObject result) {
            write({{"type","item.completed"},{"item",QJsonObject{{"type","mcp_tool_call"},{"status","completed"},
                {"tool","video_understanding."+name},{"server","codex_apps"},{"arguments",params},{"result",result}}}});
        };
        if (behavior=="blocked") write({{"type","item.started"},{"item",QJsonObject{{"type","command_execution"}}}});
        tool("get_metadata",{{"path",clip}},{{"structured_content",QJsonObject{{"source_ref","sediment://file_synthetic"}}}});
        if (behavior!="absent") tool("video_view",{{"source_ref","sediment://file_synthetic"}},
            {{"content",QJsonArray{QJsonObject{{"type","image"},{"data","synthetic"}}}}});
        if (behavior=="stale") QThread::msleep(350);
        if (behavior=="trim" && qAbs(MediaEngine::probe(clip)["durationMs"].toInteger()-3000)>50) return 6;
        answer=scenes(behavior=="trim"?3000:4000);
    } else if (args.join(' ').contains("--image=")) {
        QJsonArray images;
        // Match each helper's requested image schema, one entry per actual input.
#ifdef Q_OS_WIN
        for (auto arg : args) if (arg.startsWith("--image="))
            images.append(QJsonObject{{"description","逐帧观察"},{"ocr",QJsonArray{}}});
        answer=QString::fromUtf8(json({{"segments",images}}));
#else
        for (auto arg : args) if (arg.startsWith("--image=")) images.append("逐帧观察");
        answer=QString::fromUtf8(json({{"descriptions",images}}));
#endif
    } else {
        if (!text.contains("videoScenes") || !text.contains("第二段蓝色")) return 4;
        if (behavior=="trim") answer=R"({"shots":[{"source":1,"inMs":2000,"durationMs":1500}],"summary":"蓝色片段"})";
        else answer=R"({"shots":[{"source":1,"inMs":2000,"durationMs":2000}],"summary":"蓝色片段"})";
    }
    write({{"type","item.completed"},{"item",QJsonObject{{"type","agent_message"},{"text",answer}}}});
    write({{"type","turn.completed"},{"usage",QJsonObject{{"input_tokens",13},{"output_tokens",8}}}});
    return 0;
}

void workflow(const QString &source,const QString &root,QString mode) {
    const bool live=mode=="live",film=live||mode=="film"||mode=="trim";
    const auto logDir = Diagnostics::logDirectory(root);
    Diagnostics::Session logs(logDir);
    qputenv("ANT_TEST_VIDEO_REPLY",mode.toUtf8());
    MediaEngine media;
    Studio studio(root,&media);
    Store db(root);
    studio.newProject("色彩剪辑");
    const auto pid=studio.projectId();
    const auto binary=live?QString():QCoreApplication::applicationFilePath();
    if (mode=="direct") {
        // Missing credentials must fail in the video path even for a supplied script.
        require(studio.saveConnection({{"id","direct"},{"kind","api"},{"endpoint","https://api.openai.com/v1"},
            {"visionAuto",false},{"model","gpt-6.2-astra"}}),studio.error());
        require(studio.chooseChatModel("direct",VideoChannel::model),studio.error());
    } else {
        require(studio.saveConnection({{"id","codex-official"},{"kind","codex"},{"model","gpt-6.2-astra"},
                                       {"cliPath",binary}}),studio.error());
        const bool useDefault=mode=="default" || mode=="older" || (live && QCoreApplication::arguments().contains("--default"));
        require(studio.chooseChatModel("codex-official",useDefault?QString():VideoChannel::model),studio.error());
    }
    studio.importBinUrls({QUrl::fromLocalFile(source)});
    waitFor([&]{return !studio.busy() && studio.assetCount()==1;});
    const auto aid=studio.project().value("assets").toList().first().toMap().value("id").toString();
    if (mode=="trim") {
        studio.dropTimelineAsset(aid,0);
        const auto clip=db.get("documents",pid)["clips"].toArray().first().toObject()["id"].toString();
        studio.perform("split",{{"clipId",clip},{"atMs",3500}});
        const auto last=db.get("documents",pid)["clips"].toArray().last().toObject()["id"].toString();
        studio.perform("setClipEnabled",{{"clipId",last},{"enabled",false}});
        studio.perform("trim",{{"clipId",clip},{"inMs",500},{"durationMs",3000}});
        require(studio.error().isEmpty() && last!=clip,"setting up the edited timeline");
    }
    const auto before=db.get("documents",pid);
    if (mode=="direct") {
        require(studio.startFilm("none","AI 智能剪辑，文案：“看，蓝色的天空。”",{{"voice",false},{"captions",true}}),studio.error());
    } else if (film) {
        require(studio.startFilm("none","AI 智能剪辑，只选取蓝色的完整镜头做成视频，不加任何包装。",{{"voice",false},{"captions",false}}),studio.error());
    } else studio.reidentifyAsset(aid);
    QJsonObject job;
    QString phase;
    bool stopped=false;
    waitFor([&]{
        for (auto v:db.list("jobs")) if(v.toObject()["projectId"]==pid) job=v.toObject();
        if (phase!=job.value("phase").toString()) {
            phase=job.value("phase").toString();
            if (live) std::cerr<<phase.toStdString()<<std::endl;
        }
        if (mode=="stale" && !stopped && phase.contains("Codex 正在查看")) {
            stopped=true;require(QFile::remove(source),"remove synthetic original");
        }
        if (mode=="slow" && !stopped && phase.contains("Codex 正在查看")) {
            stopped=true;studio.cancelJob(job.value("id").toString());
        }
        return !job.isEmpty() && QStringList{"completed","cancelled","failed"}.contains(job["status"].toString());
    },live?480000:60000);
    const auto events=logEvents(logDir);
    if (live) for (auto line : events.split('\n'))
        if (line.contains("analysis.video")) std::cerr<<line.constData()<<std::endl;
    require(!events.contains("sediment://") && !events.contains("private_source") && !events.contains("第二段蓝色"),"sensitive logs");
    if (mode=="direct") {
        require(job["status"]=="failed" && events.contains("openai_video") && events.contains("video_missing_key") &&
            db.get("documents",pid)==before,"direct selection did not enter the video path or missing key not rejected");
        return;
    }
    if (mode=="stale") {
        require(stopped && job["status"]=="failed" && events.contains("source_changed") &&
            job["analysis"].toArray().isEmpty() && db.get("documents",pid)==before,"stale source accepted");
        return;
    }
    if (mode=="slow" || mode=="blocked") {
        require(job["status"]==(stopped?"cancelled":"failed") &&
            events.contains(stopped?"\"result\":\"cancelled\"":"unexpected_tool") && db.get("documents",pid)==before,
            "cancellation or unexpected tool protection");
        return;
    }
    require(job["status"]=="completed",mode+" "+job.value("error").toString()+" "+studio.error());
    const auto ref=job.value("analysis").toArray().first().toObject();
    const auto data=db.get(SourceAnalysis::dataSpace,ref["ref"].toString());
    if (mode=="absent" || mode=="older") {
        require(events.contains(mode=="older"?"codex_default_not_video":"codex_video_not_read") && ref.value("activityVideo")=="fallback" &&
            !data.contains("videoRoute") && !data.value("segments").toArray().isEmpty(),"fallback missing");
        return;
    }
    require(events.contains("analysis.video") && data.value("videoRoute")=="codex_video","actual video read missing");
    if (!film) {
        require(data["segments"].toArray().size()==2 && db.get("documents",pid)==before,"reanalysis changed document");
        const auto digest=ref["contentId"].toString();
        auto subset=ranges();
        require(SourceAnalysis::lookup(db,digest,ref["sourceRanges"].toArray())["videoRoute"]=="codex_video" &&
            SourceAnalysis::lookup(db,digest,subset).isEmpty() && SourceAnalysis::reuseSamples(db,digest,subset).isEmpty() &&
            subset==ranges(),"incompatible cached video scope");
        return;
    }
    auto clips=db.get("documents",pid)["clips"].toArray();
    if (mode=="trim") {
        require(ref["sourceRanges"].toArray()==QJsonArray{QJsonObject{{"startMs",500},{"endMs",3500}}} &&
            data["segments"].toArray().last().toObject()["startMs"]==2000,"wrong retained timeline window");
    }
    int applied=0;
    for (auto v : clips) {
        const auto clip=v.toObject();
        if (clip["disabled"].toBool()) continue;
        ++applied;
        std::cerr<<"cut "<<clip["inMs"].toInteger()<<" + "<<clip["durationMs"].toInteger()<<std::endl;
        require(qAbs(clip["inMs"].toInteger()-2000)<150 && qAbs(clip["durationMs"].toInteger()-(mode=="trim"?1500:2000))<150,"bad edit");
    }
    require(applied==1,"missing edit");
    studio.undo();
    require(db.get("documents",pid)["clips"]==before["clips"],"undo failed");
    studio.redo();
    require(db.get("documents",pid)["clips"].toArray()==clips,"redo failed");
    studio.goHome();
    studio.openProject(pid);
    require(db.get("documents",pid)["clips"].toArray()==clips,"reopen failed");
}
}
int main(int argc,char **argv) {
    if (argc>1 && (QByteArray(argv[1])=="exec" || QByteArray(argv[1])=="app-server")) {
        QCoreApplication cli(argc,argv);
        return fakeCodex(cli.arguments());
    }
    QGuiApplication app(argc,argv);
    app.setQuitOnLastWindowClosed(false);
    try {
        unit();
        QTemporaryDir tmp;
        require(tmp.isValid(),"temp");
        const auto source=tmp.filePath("private_source.mp4");
#ifdef Q_OS_WIN
        const auto encoder="libopenh264";
#else
        const auto encoder="libx264";
#endif
        require(QProcess::execute("ffmpeg",{"-v","error","-f","lavfi","-i","color=red:s=320x180:r=25:d=2",
            "-f","lavfi","-i","color=blue:s=320x180:r=25:d=2","-filter_complex","[0:v][1:v]concat=n=2:v=1:a=0",
            "-c:v",encoder,"-pix_fmt","yuv420p","-metadata","title=private_source",source})==0,"synthetic fixture");
        if(app.arguments().contains("--live-codex")) {
            workflow(source,tmp.filePath("live"),"live");
        } else {
            const auto audio=tmp.filePath("private_source_audio.mp4");
            require(QProcess::execute("ffmpeg",{"-v","error","-i",source,"-f","lavfi","-i","sine=frequency=880:duration=4",
                "-c:v","copy","-c:a","aac",audio})==0,"fixture audio");
            hosted(audio,tmp);
            for(const auto mode:{"direct","film","trim","default","older","absent","blocked","slow","stale"}) {
                std::cerr<<"testing "<<mode<<std::endl;
                workflow(source,tmp.filePath(mode),mode);
            }
        }
        std::cout<<"video understanding OK\n";return 0;
    } catch(const std::exception &e){std::cerr<<e.what()<<std::endl;return 1;}
}
