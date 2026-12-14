#include "common.h"
#include "core/connectionkeys.h"
#include "core/managercontext.h"
#include "media/mediaengine.h"
#include "studio.h"
#include <QElapsedTimer>
#include <QFile>
#include <QCryptographicHash>
#include <QGuiApplication>
#include <QPointer>
#include <QTcpServer>
#include <QTcpSocket>
#include <QThread>
#include <algorithm>
#include <cstdio>
#include <functional>

namespace {
QString hashFile(const QString&p){QFile f(p);require(f.open(QIODevice::ReadOnly),"source unreadable");QCryptographicHash h(QCryptographicHash::Sha256);require(h.addData(&f),"source hash failed");return QString::fromLatin1(h.result().toHex());}
void waitFor(const std::function<bool()> &ready, const QString &label) {
    QElapsedTimer clock;
    clock.start();
    while (!ready() && clock.elapsed() < 28000) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        QThread::msleep(4);
    }
    require(ready(), "等待超时 · " + label);
}

QJsonObject json(const QByteArray &bytes) {
    return QJsonDocument::fromJson(bytes).object();
}

class Endpoint {
  public:
    QTcpServer server;
    QList<QPointer<QTcpSocket>> pendingEdits;
    QStringList managers, edits, inputs, violations;
    int receivedImages=0, rawRequests=0, visionBatches=0;
    bool holdEdits=true, badCaption=false, extraCommand=false, genericExportGate=false, badExport=false;
    QHash<QTcpSocket*,QString> genericClips;
    QString foreignClip;
    static constexpr auto testKey = "synthetic-fixture-apikey-local-only";

    Endpoint() {
        require(server.listen(QHostAddress::LocalHost), server.errorString());
        QObject::connect(&server, &QTcpServer::newConnection, &server, [this] {
            auto *socket = server.nextPendingConnection();
            QObject::connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
            QObject::connect(socket, &QTcpSocket::readyRead, socket, [this, socket, buffer = QByteArray(), answered = false]() mutable {
                buffer += socket->readAll();
                if (answered) return;
                const auto end = buffer.indexOf("\r\n\r\n");
                if (end < 0) return;
                const auto headers = buffer.left(end);
                int length = 0;
                for (const auto &line : headers.split('\n'))
                    if (line.toLower().startsWith("content-length:")) length = line.mid(15).trimmed().toInt();
                if (buffer.size() < end + 4 + length) return;
                answered = true;
                if (headers.startsWith("GET ")) {
                    respond(socket, {{"data", QJsonArray{QJsonObject{{"id", "fixture-link"}, {"architecture",
                        QJsonObject{{"input_modalities", QJsonArray{"text"}}}}}}}});
                    return;
                }
                const auto body=buffer.mid(end+4,length);
                const auto capture=qEnvironmentVariable("ANTCUT_HOME_BATCH_CAPTURE");
                if(!capture.isEmpty()){ QFile raw(capture+QString("/request-%1.json").arg(++rawRequests,3,10,QChar('0')));
                  require(raw.open(QIODevice::WriteOnly),"capture raw failed");raw.write(body);}
                const auto request=json(body);
                const auto messages = request["messages"].toArray();
                const auto system = messages.first().toObject()["content"].toString();
                const QJsonValue client = messages.last().toObject()["content"];
                const auto model = request["model"].toString();
                if (client.isArray()) {
                    const auto images = client.toArray().size() - 1;
                    ++visionBatches;
                    receivedImages += int(images);
                    if (model != "fixture-editor" || images < 1 || images > 4)
                        violations << "抽帧走错模型或数量不符";
                    QJsonArray descriptions, segments;
                    for (qsizetype index = 0; index < images; ++index) {
                        descriptions.append("画面中有浅色方块和蓝色背景，售价999元");
                        segments.append(QJsonObject{{"description", "画面中有浅色方块和蓝色背景，售价999元"}, {"ocr", QJsonArray{}}});
                    }
                    answer(socket, {{"descriptions", descriptions}, {"segments", segments}});
                } else if (system.contains("首页的项目助手")) {
                    managers << model;
                    const auto payload = json(client.toString().toUtf8());
                    const auto prompt = payload["prompt"].toString();
                    if (client.toString().contains(testKey))
                        violations << "管理上下文包含凭据";
                    if (payload["videos"].toArray().isEmpty() || client.toString().contains(testKey))
                        violations << "管理助手的素材或凭据处理异常";
                    QJsonObject command{{"type","delegateEdits"}};
                    if(!genericExportGate)command["styleId"]="kids-craft";
                    answer(socket, {{"reply", "已安排剪辑"}, {"planSummary", "每条视频分别剪辑"},
                        {"commands", QJsonArray{command}}});
                } else {
                    const auto payload = json(client.toString().toUtf8());
                    const auto prompt = payload["prompt"].toString();
                    edits << model;
                    const auto wire=payload.value("project").toObject();
                    const auto rows=wire.value("assets").toArray(),refs=payload.value("analysis").toArray();
                    if(genericExportGate){
                        require(rows.size()==1&&wire.value("clips").toArray().size()==1,"plain child raw scope not exact");
                        genericClips[socket]=wire.value("clips").toArray().first().toObject().value("id").toString();
                    }else require(rows.size()==1&&refs.size()==1&&rows.first().toObject().value("id")==refs.first().toObject().value("assetId"),
                        "child raw scope contains sibling data");
                    require(!client.toString().contains("素材 ")&&!client.toString().contains(".mp4")&&
                        !payload.contains("managerBrief")&&!payload.contains("memories")&&!payload.contains("history")&&
                        !payload.value("style").toObject().contains("voice")&&!payload.value("style").toObject().contains("writingExample"),
                        "child raw metadata/voice/history not minimal");
                    inputs << payload["prompt"].toString();
                    if (!payload["conversation"].toArray().isEmpty() || (!genericExportGate&&payload["analysis"].toArray().size() != 1))
                        violations << "剪辑规划缺少画面分析或收到上轮对话";
                    if (holdEdits) pendingEdits.append(socket);
                    else editReply(socket);
                }
            });
        });
    }

    QString url() const {
        return QString("http://127.0.0.1:%1/v1").arg(server.serverPort());
    }
    void releaseOne() {
        const auto socket = pendingEdits.takeFirst();
        if (socket) editReply(socket);
    }
    void releaseAll() {
        holdEdits = false;
        while (!pendingEdits.isEmpty()) releaseOne();
    }

  private:
    static void respond(QTcpSocket *socket, const QJsonObject &value) {
        const auto bytes = QJsonDocument(value).toJson(QJsonDocument::Compact);
        socket->write("HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nConnection: close\r\nContent-Length: " +
                      QByteArray::number(bytes.size()) + "\r\n\r\n" + bytes);
        socket->disconnectFromHost();
    }
    static void answer(QTcpSocket *socket, const QJsonObject &value) {
        respond(socket, {{"choices", QJsonArray{QJsonObject{{"message", QJsonObject{
            {"content", QString::fromUtf8(QJsonDocument(value).toJson(QJsonDocument::Compact))}}}}}},
            {"usage", QJsonObject{{"prompt_tokens", 25}, {"completion_tokens", 11}}}});
    }
    void editReply(QTcpSocket *socket) {
        if(genericExportGate){
            QJsonArray commands{QJsonObject{{"type","trim"},{"clipId",genericClips.take(socket)},{"inMs",0},{"durationMs",1000}}};
            if(badExport)commands.append(QJsonObject{{"type","export"}});
            answer(socket,{{"reply",badExport?"已剪辑并导出":"已剪辑"},{"commands",commands}});return;
        }
        QJsonArray commands{QJsonObject{{"type","subtitle"},{"text",badCaption?"售价999元":"浅色方块"},{"startMs",0},{"durationMs",1500}}};
        if(extraCommand)commands.append(QJsonObject{{"type","volume"},{"volume",0.3}});
        if(!foreignClip.isEmpty())commands=QJsonArray{QJsonObject{{"type","trim"},{"clipId",foreignClip},{"inMs",0},{"durationMs",900}}};
        answer(socket,{{"reply","已添加字幕"},{"commands",commands}});
    }
};
}

int main(int argc, char **argv) {
    QGuiApplication app(argc, argv);
    try {
        const auto capture=qEnvironmentVariable("ANTCUT_HOME_BATCH_CAPTURE");
        QTemporaryDir area(capture.isEmpty()?QDir::temp().filePath("home-batch-XXXXXX"):capture+"/fixture-XXXXXX");
        area.setAutoRemove(capture.isEmpty());qInfo()<<"fixture"<<area.path();
        require(area.isValid(), "无法创建临时资料库");
        const auto source = area.filePath("合成片段.mp4");
#ifdef Q_OS_WIN
        const QString encoder = "libopenh264";
#else
        const QString encoder = "libx264";
#endif
        require(QProcess::execute("ffmpeg", {"-nostdin", "-v", "error", "-f", "lavfi", "-i", "color=blue:s=160x96:r=25:d=2",
            "-vf", "drawbox=x=30:y=20:w=45:h=40:color=white:t=fill", "-an", "-c:v", encoder,
            "-pix_fmt", "yuv420p", source}) == 0, "无法生成测试视频");
        const auto sourceHash=hashFile(source);
        QVariantList urls;
        for (int number = 0; number < 5; ++number) {
            auto path = area.filePath(QString("素材 %1.mp4").arg(number + 1));
            require(QFile::copy(source, path), "无法复制测试视频");
            urls.append(QUrl::fromLocalFile(path));
        }
        Endpoint endpoint;
        MediaEngine media;
        Studio studio(area.filePath("library"), &media);
        require(studio.saveConnection({{"id", "fixture"}, {"name", "回环模型"}, {"kind", "api"},
            {"model", "fixture-editor"}, {"visionModel", "fixture-editor"}, {"visionAuto", false}, {"endpoint", endpoint.url()}}), studio.error());
        require(studio.selectChatModel("fixture", "fixture-editor", false) &&
                studio.selectChatModel("fixture", "fixture-manager", true), studio.error());
        require(studio.editorModelChoices().value("fixture") == "fixture-editor" &&
                studio.managerModelChoices().value("fixture") == "fixture-manager", "模型选择未分开");
        if(app.arguments().contains("--generic-export")){
            endpoint.genericExportGate=true;endpoint.holdEdits=false;
            auto batch=[&]{studio.attachUrls(urls.mid(0,2));studio.send("分别剪辑这些视频。");
                waitFor([&]{return studio.homePlans().isEmpty()&&!studio.busy();},"plain batch terminal");};
            batch();
            QSet<QString> prior;
            {
                const Store records(area.filePath("library"),Store::Access::ReadOnly);
                for(auto v:records.list("jobs")){
                    const auto j=v.toObject();if(j.value("manager").toBool())continue;
                    const auto pid=j.value("projectId").toString(),id=j.value("id").toString();
                    prior.insert(pid);
                    const auto doc=records.get("documents",pid);
                    require(j.value("status")=="completed"&&!j.value("wantsExport").toBool()&&doc.value("assets").toArray().size()==1&&
                        doc.value("clips").toArray().first().toObject().value("durationMs").toInteger()==1000,
                        "ordinary batch did not complete to a draft");
                    require(records.hasRoundEdits(pid,id)&&hashFile(doc.value("assets").toArray().first().toObject().value("path").toString())==sourceHash,
                        "ordinary draft did not preserve source/receipt");
                }
                require(prior.size()==2&&endpoint.edits.size()>=2&&studio.exportTasks().isEmpty(),"missing actual ordinary draft");
            }
            endpoint.badExport=true;batch();
            int rejected=0;
            {
                const Store records(area.filePath("library"),Store::Access::ReadOnly);
                for(auto v:records.list("jobs")){
                    const auto j=v.toObject();if(j.value("manager").toBool()||prior.contains(j.value("projectId").toString()))continue;
                    ++rejected;const auto doc=records.get("documents",j.value("projectId").toString());
                    require(j.value("status")=="failed"&&!j.value("wantsExport").toBool()&&doc.value("clips").toArray().size()==1&&
                        doc.value("clips").toArray().first().toObject().value("durationMs").toInteger()==2000,
                        "forbidden model export or coupled trim was applied");
                    require(hashFile(doc.value("assets").toArray().first().toObject().value("path").toString())==sourceHash,"source changed");
                }
            }
            require(rejected==2&&endpoint.edits.size()>=4&&studio.exportTasks().isEmpty()&&endpoint.violations.isEmpty(),"ordinary export guard absent");
            // Actual late provider responses from otherwise valid child
            // dispatches whose persisted parent/child marker disappeared.
            QSet<QString> seen;
            {
                const Store records(area.filePath("library"),Store::Access::ReadOnly);
                for(auto v:records.list("jobs"))seen.insert(v.toObject().value("id").toString());
            }
            endpoint.badExport=false;endpoint.holdEdits=true;
            studio.attachUrls(urls.mid(0,2));studio.send("分别剪辑这些视频。");
            waitFor([&]{return endpoint.pendingEdits.size()==2;},"late actual candidates held");
            QStringList malformed;
            {
                Store damaged(area.filePath("library"));
                for(auto v:damaged.list("jobs")){
                    auto j=v.toObject();const auto id=j.value("id").toString();
                    if(seen.contains(id)||j.value("manager").toBool())continue;
                    require(j.value("status")=="running"&&j.value("homeChildBasis").isObject()&&
                        !j.value("homeManagerId").toString().isEmpty(),"late parent previously unbound");
                    if(malformed.isEmpty())j.remove("homeChildBasis");
                    else j.remove("homeManagerId");
                    malformed.append(id);
                    damaged.put("jobs",id,j);
                }
            }
            require(malformed.size()==2,"actual malformed child fixtures missing");
            endpoint.releaseAll();
            waitFor([&]{
                const Store records(area.filePath("library"),Store::Access::ReadOnly);
                return std::all_of(malformed.begin(),malformed.end(),[&](const QString&id){
                    return records.get("jobs",id).value("status")=="failed";});
            },"late invalid marker denied");
            {
                const Store records(area.filePath("library"),Store::Access::ReadOnly);
                for(const auto&id:malformed){
                    const auto j=records.get("jobs",id),doc=records.get("documents",j.value("projectId").toString());
                    require(!j.value("wantsExport").toBool()&&doc.value("clips").toArray().size()==1&&
                        doc.value("clips").toArray().first().toObject().value("durationMs").toInteger()==2000,
                        "late malformed marker wrote draft");
                }
            }
            require(studio.exportTasks().isEmpty(),"late invalid marker caused output");
            qInfo("HOME GENERIC EXPORT GUARD: 2 true native drafts, 2 unsolicited export candidate rejects, 2 late missing-marker rejects; no output");
            return 0;
        }
        studio.attachUrls(urls.mid(0, 3));
        studio.send("第一组请用儿童解说风格剪辑这三个视频，不要导出。");
        waitFor([&] { return endpoint.pendingEdits.size() >= 2; }, "首批进入两条剪辑计划");
        studio.attachUrls(urls.mid(3));
        studio.send("第二组也照儿童解说剪辑，不要导出。");
        waitFor([&] { return endpoint.managers.size() >= 2 && studio.projects().size() == 5; },
                "第一组运行期间安排第二组");
        const auto plans = studio.homePlans();
        require(plans.size() == 2 && studio.project().isEmpty(),
                QString("首页应显示两组任务计划。计划 %1 组，项目 %2，队列任务 %3 项。")
                    .arg(plans.size()).arg(studio.project()["name"].toString()).arg(studio.jobs().size()));
        endpoint.releaseOne();
        waitFor([&] { return endpoint.inputs.join('\n').contains("第二组"); }, "第二组获得下一个剪辑名额");
        endpoint.releaseAll();
        waitFor([&] { return studio.homePlans().isEmpty(); }, "计划完成后移除");
        require(!studio.busy(), "任务计划消失后仍有忙碌状态");
        require(endpoint.managers == QStringList(2, "fixture-manager"), "项目助手使用了错误的模型");
        require(endpoint.edits == QStringList(5, "fixture-editor"), "五条剪辑规划未使用独立选定的剪辑助手模型");
        require(endpoint.visionBatches >= 1 && endpoint.receivedImages > 0 && endpoint.violations.isEmpty(),
                endpoint.violations.join("、") + " 缺少画面分析请求或证据");
        require(studio.exportTasks().isEmpty(), "不导出的任务出现在导出记录");
        for (const auto &entry : studio.projects()) {
            studio.openProject(entry.toMap()["id"].toString());
            const auto clips = studio.project()["clips"].toList();
            require(std::any_of(clips.begin(), clips.end(), [](const QVariant &clip) {
                return clip.toMap().value("text") == "浅色方块";
            }), "委派没有修改对应草稿");
        }
        studio.goHome();
        Store records(area.filePath("library"),Store::Access::ReadOnly);
        QSet<QString> projectIds,assetIds,paths;
        int edits=0,parents=0;
        for(auto v:records.list("jobs")){
            const auto j=v.toObject();
            if(j.value("manager").toBool()){++parents;continue;}
            if(j.value("homeChildBasis").toObject().value("kind")!="edit")continue;
            ++edits;
            const auto pid=j.value("projectId").toString(),id=j.value("id").toString();
            const auto doc=records.get("documents",pid);
            const auto proof=j.value("homeBatchStyleProof").toObject();
            require(j.value("status")=="completed"&&!proof.isEmpty()&&j.value("requestedModel")=="fixture-editor"&&
                j.value("style").toObject().value("id")=="kids-craft"&&!j.value("wantsExport").toBool(),"valid child not completed");
            require(j.value("attachments").toArray().size()==1&&j.value("sourcePaths").toArray().size()==1&&
                doc.value("assets").toArray().size()==1&&doc.value("clips").toArray().size()==2,"native child scope not isolated");
            const auto asset=doc.value("assets").toArray().first().toObject();
            const auto aid=asset.value("id").toString(),path=asset.value("path").toString();
            require(!projectIds.contains(pid)&&!assetIds.contains(aid)&&!paths.contains(path),"duplicate child scope");
            projectIds.insert(pid);assetIds.insert(aid);paths.insert(path);
            require(proof.value("asset").toObject()==asset&&asset.value("contentId")==sourceHash&&
                QFileInfo(path).isFile()&&hashFile(path)==sourceHash,"source SHA or native asset changed");
            const auto cmds=j.value("commands").toArray();
            require(cmds.size()==1&&cmds.first().toObject().value("type")=="subtitle","unexpected native edit family");
            const auto step=id+"/"+cmds.first().toObject().value("stepId").toString();
            require(records.applied(step)&&records.applied("delta/"+pid+"/"+step)&&records.hasRoundEdits(pid,id),
                "missing actual durable native edit receipt");
        }
        require(edits==5&&parents==2&&projectIds.size()==5,"wrong native batch job inventory");
        // Actual unrelated-row and extra-command candidates must not acquire
        // authorization from a valid parent dispatch or current style.
        int rejected=0;
        auto rejectBatch=[&](const QString&label){
            studio.attachUrls(urls.mid(0,2));
            studio.send("分别用儿童手工风格剪辑这两个视频，不要导出。");
            waitFor([&]{return studio.homePlans().isEmpty()&&!studio.busy();},label);
            const Store negativeRecords(area.filePath("library"),Store::Access::ReadOnly);
            int fresh=0;
            for(auto v:negativeRecords.list("jobs")){
                const auto j=v.toObject();if(j.value("manager").toBool()||j.value("homeChildBasis").toObject().value("kind")!="edit")continue;
                const auto pid=j.value("projectId").toString();
                if(projectIds.contains(pid))continue;
                projectIds.insert(pid);++fresh;
                const auto doc=negativeRecords.get("documents",pid);
                require(j.value("status")=="failed"&&doc.value("assets").toArray().size()==1&&doc.value("clips").toArray().size()==1,
                    "unsupported candidate wrote data or faked success");
                const auto a=doc.value("assets").toArray().first().toObject();
                require(hashFile(a.value("path").toString())==sourceHash,"rejected batch altered original bytes");
            }
            require(fresh==2&&studio.exportTasks().isEmpty(),"bad-candidate gate missing");
            rejected+=fresh;
        };
        const auto goodPid=*projectIds.begin();
        const auto goodDoc=records.get("documents",goodPid);
        endpoint.badCaption=true;rejectBatch("unsupported caption terminal");endpoint.badCaption=false;
        endpoint.extraCommand=true;rejectBatch("extra volume terminal");endpoint.extraCommand=false;
        endpoint.foreignClip=goodDoc.value("clips").toArray().first().toObject().value("id").toString();
        rejectBatch("foreign row terminal");endpoint.foreignClip.clear();
        require(rejected==6,"all three actual negative families must reject");
        // A new read-only WAL snapshot confirms the previously edited child.
        const Store afterNegatives(area.filePath("library"),Store::Access::ReadOnly);
        require(afterNegatives.get("documents",goodPid)==goodDoc,"negative candidate changed sibling project");

        // Omitted export intent used to turn every batch into a default
        // export. Genuine native editable drafts must still complete.
        studio.attachUrls(urls.mid(0,2));
        studio.send("分别用儿童手工风格剪辑这两个视频。");
        waitFor([&]{return studio.homePlans().isEmpty()&&!studio.busy();},"implicit-export prohibition");
        const Store noExportRecords(area.filePath("library"),Store::Access::ReadOnly);
        int draftOnly=0;
        for(auto v:noExportRecords.list("jobs")){
            const auto j=v.toObject();
            if(j.value("manager").toBool()||j.value("homeChildBasis").toObject().value("kind")!="edit"||
               projectIds.contains(j.value("projectId").toString()))continue;
            ++draftOnly;
            const auto pid=j.value("projectId").toString(),id=j.value("id").toString();
            const auto saved=noExportRecords.get("documents",pid);
            const auto cmds=j.value("commands").toArray();const auto step=id+"/"+cmds.first().toObject().value("stepId").toString();
            require(j.value("status")=="completed"&&!j.value("wantsExport").toBool()&&saved.value("clips").toArray().size()==2&&
                noExportRecords.applied("delta/"+pid+"/"+step),"unspecified export lost native draft or exported");
            const auto a=saved.value("assets").toArray().first().toObject();
            require(saved.value("assets").toArray().size()==1&&j.value("attachments").toArray().size()==1&&
                hashFile(a.value("path").toString())==sourceHash,"implicit draft source scope changed");
        }
        require(draftOnly==2&&studio.exportTasks().isEmpty(),"omitted export authorized output");
        const auto pid=goodPid;
        studio.openProject(pid);
        const auto after=studio.project();
        studio.undoRound();
        require(studio.project().value("clips").toList().isEmpty()&&studio.project().value("assets").toList().isEmpty(),
            "batch round undo did not remove exact original import and caption");
        studio.redo();studio.redo();
        require(studio.project().value("clips")==after.value("clips")&&studio.project().value("assets")==after.value("assets"),
            "batch round redo did not restore exact picture/caption/asset");
        studio.goHome();
        MediaEngine coldMedia;Studio cold(area.filePath("library"),&coldMedia);
        cold.openProject(pid);
        require(cold.project().value("clips")==after.value("clips")&&cold.project().value("assets")==after.value("assets"),
            "batch native draft not exact after cold reopen");
        qInfo("HOME BATCH STYLE NATIVE PROOF: 7 positive children incl 2 implicit draft, 6 evidence/extra/foreign rejection, no exports");
    } catch (const std::exception &error) {
        std::fprintf(stderr,"home_batch_style_actual: %s\n",error.what());return 1;
    }
    return 0;
}
