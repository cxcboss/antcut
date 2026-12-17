#include "core/diagnostics.h"
#include "core/edits.h"
#include "media/mediaengine.h"
#include "media/motiongraphics.h"
#include "studio.h"
// Only C++ fixture implementations need these pure host proof headers.
// Qt moc's lexical parser cannot consume their raw-regex declarations.
#ifndef Q_MOC_RUN
#include "legacyscoped.h"
#include "sourcescopecertificate.h"
#include "core/sourceanalysis.h"
#endif
#include "../reference_model_fixture.h"
#include "../journey_model_fixture.h"
#include <QCryptographicHash>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QImage>
#include <QInputMethodEvent>
#include <QJsonDocument>
#include <QKeyEvent>
#include <QKeySequence>
#include <QNativeGestureEvent>
#include <QPointingDevice>
#include <QProcess>
#include <QPainter>
#include <QPainterPath>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QSettings>
#include <QTemporaryDir>
#include <QtQuickTest/quicktest.h>
#include <memory>
#ifdef Q_OS_MACOS
#include <crt_externs.h>
#include <spawn.h>
#include <sys/wait.h>
#endif

// Keep fixture creation independent of Qt's process-wide child notifier.
static int runFixtureTool(const QString &program, const QStringList &args) {
#ifdef Q_OS_MACOS
    QList<QByteArray> words{program.toUtf8()};
    for (const auto &arg : args) words.append(arg.toUtf8());
    QList<char *> argv;
    for (auto &word : words) argv.append(word.data());
    argv.append(nullptr);
    pid_t child = 0;
    if (posix_spawnp(&child, argv.first(), nullptr, nullptr, argv.data(), *_NSGetEnviron())) return -1;
    int status = 0;
    while (waitpid(child, &status, 0) < 0)
        if (errno != EINTR) return -1;
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
#else
    return QProcess::execute(program, args);
#endif
}

class InspectorTest final : public QObject {
    Q_OBJECT
    QTemporaryDir sandbox;
    QString pendingFixtureRoot,pendingFixtureProject,pendingFixtureId;
    QString dialogueFixtureRoot,dialogueFixtureProject,dialogueQuestionJob,dialogueQueryJob;
    std::unique_ptr<MediaEngine> media;
    std::unique_ptr<Studio> studio;
    std::unique_ptr<SampleEndpoint> styleCloud;
    std::unique_ptr<JourneyEndpoint> journeyCloud;
    std::unique_ptr<Diagnostics::Session> logSession;
    QUrl openedLogFolder;
    bool bumpedTargetRevision = false;
    bool injectedProjectBoundary = false;

    void ffmpeg(QStringList arguments) {
        arguments.prepend("-y");
        arguments.prepend("error");
        arguments.prepend("-v");
        if (runFixtureTool("ffmpeg", arguments) != 0)
            qFatal("Could not create the local 2.4-second inspector test fixture");
    }

    static bool yellowOnTop(const QImage &frame) {
        if (frame.isNull()) return false;
        int upper = 0, lower = 0, outline = 0;
        for (int y = 0; y < frame.height(); ++y) {
            for (int x = 0; x < frame.width(); ++x) {
                const QColor color = frame.pixelColor(x, y);
                if (y < frame.height() / 2 && color.red() > 150 && color.blue() > 150 &&
                    color.green() < qMin(color.red(), color.blue()) - 65)
                    ++outline;
                if (color.red() > 175 && color.green() > 145 && color.red() - color.blue() > 65) {
                    if (y < frame.height() / 2) ++upper;
                    else ++lower;
                }
            }
        }
        return upper > 35 && lower < 4 && outline > 45;
    }
    static QVariantMap portraitCaptionStats(const QImage &frame) {
        if (frame.isNull()) return {};
        QRect ink;
        int outline = 0;
        for (int y = 0; y < frame.height(); ++y) {
            for (int x = 0; x < frame.width(); ++x) {
                const auto pixel = frame.pixelColor(x, y);
                if (pixel.red() > 213 && pixel.green() > 177 && pixel.blue() < 141)
                    ink = ink.united(QRect(x, y, 1, 1));
                if (pixel.red() > 85 && pixel.red() < 160 && pixel.green() < 100 &&
                    pixel.blue() > 72 && pixel.blue() < 140)
                    ++outline;
            }
        }
        return {{"width", frame.width()}, {"height", frame.height()}, {"inkHeight", ink.height()},
                {"x", double(ink.center().x()) / frame.width()}, {"y", double(ink.center().y()) / frame.height()},
                {"outline", outline}};
    }

  public:
    Q_INVOKABLE QString configureJourneyEndpoint() {
        return configureJourneyEndpointImpl(false);
    }
    Q_INVOKABLE QString configureStrictJourneyEndpoint() {
        return configureJourneyEndpointImpl(true);
    }
    QString configureJourneyEndpointImpl(bool capture) {
        journeyCloud=std::make_unique<JourneyEndpoint>(capture);
        const QString id="journey-loopback";
        const auto endpoint=QString("http://127.0.0.1:%1/v1").arg(journeyCloud->server.serverPort());
        if(!studio->saveConnection({{"id",id},{"name","隔离测试模型"},{"kind","api"},{"model","mimo-journey"},
                                   {"visionAuto",false},{"endpoint",endpoint}}))
            qFatal("Could not configure offline journey fixture");
        return id;
    }
    Q_INVOKABLE int journeyPendingTicket() const {
        if(!journeyCloud || journeyCloud->requests.isEmpty()) return 0;
        int best=0;
        for(auto it=journeyCloud->requests.cbegin();it!=journeyCloud->requests.cend();++it)
            if(it.value() && it.value()->state()==QAbstractSocket::ConnectedState) best=qMax(best,it.key());
        return best;
    }
    Q_INVOKABLE QVariantMap journeyRequest(int ticket) const {
        return !journeyCloud||ticket<=0||ticket>journeyCloud->plans.size()?QVariantMap{}:journeyCloud->plans.at(ticket-1).toVariantMap();
    }
    Q_INVOKABLE int strictJourneyPostCount() const {
        return journeyCloud?journeyCloud->rawPosts.size():0;
    }
    Q_INVOKABLE QString strictJourneyRawPost(int index) const {
        return !journeyCloud||index<0||index>=journeyCloud->rawPosts.size()?QString{}:
            QString::fromUtf8(journeyCloud->rawPosts.at(index));
    }
    Q_INVOKABLE bool journeyReply(int ticket,const QVariantList &changes,bool fail=false) {
        return journeyCloud && journeyCloud->reply(ticket,QJsonArray::fromVariantList(changes),fail);
    }
    Q_INVOKABLE QString journeyStandardTextKey(QQuickItem *input, bool redo) {
        input->forceActiveFocus();
        const QKeySequence sequence(redo ? QKeySequence::Redo : QKeySequence::Undo);
        // Validate the text control's actual standard-key handling independently
        // of QTest's offscreen window activation and native-menu focus.
        const auto stroke = sequence[0];
        QKeyEvent press(QEvent::KeyPress, stroke.key(), stroke.keyboardModifiers());
        QGuiApplication::sendEvent(input, &press);
        QKeyEvent release(QEvent::KeyRelease, stroke.key(), stroke.keyboardModifiers());
        QGuiApplication::sendEvent(input, &release);
        return sequence.toString(QKeySequence::PortableText);
    }
    Q_INVOKABLE void journeyPreedit(QQuickItem *input, const QString &text) {
        input->forceActiveFocus();
        QInputMethodEvent e(text, {});
        QGuiApplication::sendEvent(input, &e);
    }
    Q_INVOKABLE QVariantMap journeySavedProject(const QString &id) {
        Store store(pendingFixtureRoot.isEmpty()?sandbox.path():pendingFixtureRoot);return store.get("documents",id).toVariantMap();
    }
    // Read-only test fixture evidence. Every value below comes from the
    // isolated native Store, not the assistant message or QML view model.
    Q_INVOKABLE QVariantMap strictSavedSnapshot(const QString &id) {
        Store store(sandbox.path());
        const auto doc=store.get("documents",id);
        return {{"document",doc.toVariantMap()},{"hash",ScopeEvidence::snapshotHash(doc)},
            {"raw",QString::fromUtf8(QJsonDocument(doc).toJson(QJsonDocument::Compact))}};
    }
    Q_INVOKABLE bool starterReceipt(const QString &pid,const QString &jid) {
        Store store(sandbox.path());
        const auto doc=store.get("documents",pid),job=store.get("jobs",jid);
        const auto commands=job.value("commands").toArray(),assets=doc.value("assets").toArray();
        if(job.value("status")!="completed"||commands.size()!=1||assets.size()!=1)return false;
        const auto command=commands.first().toObject(),asset=assets.first().toObject();
        const auto verified=job.value("verifiedSteps").toArray();
        if(verified.size()!=1||verified.first().toObject().value("result")!="saved"||
           verified.first().toObject().value("command").toObject().value("type")!="assembleVideo")return false;
        if(command.value("type")!="assembleVideo"||command.value("stepId").toString().isEmpty())return false;
        const auto step=jid+"/"+command.value("stepId").toString();
        const auto receipt=store.get("wholeStyleWriteReceipts",step),marker=store.get("wholeStyleRounds",jid);
        const auto hash=ScopeEvidence::snapshotHash(job.value("providerWholeScopeAtSend").toObject());
        if(receipt.value("version")!=1||receipt.value("projectId")!=pid||receipt.value("jobId")!=jid||
           marker.value("version")!=1||marker.value("proofHash")!=hash||receipt.value("proofHash")!=hash||
           receipt.value("afterRevision")!=doc.value("revision")||
           !store.applied("delta/"+pid+"/"+step)||!store.applied(step)||!store.hasRoundEdits(pid,jid))return false;
        const auto path=QFileInfo(asset.value("path").toString()).canonicalFilePath();
        if(!path.startsWith(QFileInfo(sandbox.path()).canonicalFilePath()+"/"))return false;
        QFile f(path);QCryptographicHash h(QCryptographicHash::Sha256);
        return f.open(QIODevice::ReadOnly)&&h.addData(&f)&&QString::fromLatin1(h.result().toHex())==asset.value("contentId")&&
            receipt.value("afterHash")==ScopeEvidence::snapshotHash(doc);
    }
    Q_INVOKABLE QVariantList strictJobIds(const QString &pid) {
        Store store(sandbox.path());QVariantList ids;
        for(const auto &v:store.list("jobs")){
            const auto job=v.toObject();
            if(job.value("projectId")==pid)ids.append(job.value("id").toString());
        }
        return ids;
    }
    Q_INVOKABLE QVariantMap strictTurnEvidence(const QString &pid,const QString &prompt,
            const QVariantList &priorIds,const QVariantMap &beforeSnapshot) {
        Store store(sandbox.path());QJsonObject job;int count=0;
        for(const auto &v:store.list("jobs")){
            const auto j=v.toObject();
            if(j.value("projectId")!=pid || j.value("prompt")!=prompt ||
               priorIds.contains(j.value("id").toString()))continue;
            job=j;++count;
        }
        const auto doc=store.get("documents",pid);
        const auto before=QJsonDocument::fromJson(beforeSnapshot.value("raw").toString().toUtf8()).object();
        const auto steps=job.value("scopeBoundSteps").toArray();
        const auto step=steps.size()==1?steps.first().toObject():QJsonObject{};
        const auto jid=job.value("id").toString(),sid=step.value("stepId").toString();
        const auto key=jid+"/"+sid;
        const auto receipt=jid.isEmpty()||sid.isEmpty()?QJsonObject{}:store.get("scopedWriteReceipts",key);
        const auto afterHash=ScopeEvidence::snapshotHash(doc);
        const auto beforeHash=beforeSnapshot.value("hash").toString();
        bool exactParity=false;
        if(step.value("exactLegacy").toBool() && !before.isEmpty() && !receipt.isEmpty())
            exactParity=ScopeEvidence::snapshotHash(before)==beforeHash &&
                LegacyScoped::resultHash(before,doc,step.value("command").toObject())==step.value("exactResultHash").toString() &&
                receipt.value("exactResultHash")==step.value("exactResultHash");
        // Independently examine the current persisted native source record.
        // No fixture-supplied observation or candidate values are accepted.
        const auto refs=job.value("analysis").toArray();
        const auto cert=job.value("sourceScopeCertificate").toObject();
        const auto turn=job.value("turnExecutionContract").toObject();
        bool directionalProof=false;
        if(refs.size()==1&&count==1&&!before.isEmpty()){
            const auto ref=refs.first().toObject();
            const auto native=store.get(SourceAnalysis::dataSpace,ref.value("ref").toString());
            const auto owner=store.get("chat/"+pid,job.value("messageId").toString());
            // Independently hash this authored fixture's selected source,
            // restricted to the isolated synthetic temporary directory.
            const auto target=ScopeEvidence::referenceRow(before,cert.value("rowId").toString());
            QString sourcePath;
            for(const auto &v:before.value("assets").toArray()){
                const auto asset=v.toObject();
                if(asset.value("id")==target.value("assetId"))sourcePath=asset.value("path").toString();
            }
            const auto path=QFileInfo(sourcePath).canonicalFilePath();
            const auto root=QFileInfo(sandbox.path()).canonicalFilePath();
            QFile source(path);QCryptographicHash hash(QCryptographicHash::Sha256);
            const bool contentMatches=!root.isEmpty()&&path.startsWith(root+QDir::separator()) &&
                source.open(QIODevice::ReadOnly)&&hash.addData(&source)&&
                QString::fromLatin1(hash.result().toHex())==ref.value("contentId").toString();
            directionalProof=contentMatches&&ScopeEvidence::snapshotHash(before)==beforeHash &&
                TurnExecutionContract::directional(turn)&&SourceScope::finiteCurrent(cert,turn,job,owner,before)&&
                job.value("analysisRanges")==cert.value("ranges")&&
                SourceScope::directionalRecordCurrent(cert,before,ref,native);
        }
        bool exactRowsVerified=false;
        if(step.value("exactLegacy").toBool()&&!receipt.isEmpty()){
            const auto rows=receipt.value("exactResultRows").toArray();
            exactRowsVerified=rows.size()==1;
            for(const auto &v:rows){
                const auto saved=v.toObject(),actual=ScopeEvidence::referenceRow(doc,saved.value("id").toString());
                exactRowsVerified=exactRowsVerified&&!actual.isEmpty()&&saved.value("rowHash")==ScopeEvidence::snapshotHash(actual);
            }
        }
        return {{"count",count},{"jobId",jid},{"status",job.value("status").toString()},
            {"saved",job.value("savedTimelineEdit").toBool()},{"round",!jid.isEmpty()&&store.hasRoundEdits(pid,jid)},
            {"stepCount",steps.size()},{"step",step.toVariantMap()},{"receipt",receipt.toVariantMap()},
            {"stepApplied",!jid.isEmpty()&&!sid.isEmpty()&&store.applied(key)},
            {"deltaApplied",!jid.isEmpty()&&!sid.isEmpty()&&store.applied("delta/"+pid+"/"+key)},
            {"beforeHash",beforeHash},{"afterHash",afterHash},{"exactParity",exactParity},
            {"beforeRevision",before.value("revision").toInteger(-1)},{"afterRevision",doc.value("revision").toInteger(-1)},
            {"analysis",refs.toVariantList()},{"analysisRanges",job.value("analysisRanges").toObject().toVariantMap()},
            {"directionalProof",directionalProof},{"exactRowsVerified",exactRowsVerified},
            {"stage",job.value("stage").toString()},{"scopeReferenceAnchor",job.value("scopeReferenceAnchor").toObject().toVariantMap()},
            {"outcomePartial",job.value("outcomePartial").toBool()}};
    }
    Q_INVOKABLE QUrl uncutFilmSource(bool silentTrack) {
        const auto path=sandbox.filePath(silentTrack?"silent-track.mp4":"uncut.mp4");
        if(silentTrack)
            ffmpeg({"-f","lavfi","-i","testsrc2=size=192x108:rate=25:duration=8",
                    "-f","lavfi","-i","anullsrc=r=48000:cl=mono:d=8","-c:a","aac","-c:v","mpeg4",path});
        else
            ffmpeg({"-f","lavfi","-i","testsrc2=size=192x108:rate=25:duration=37.4",
                    "-an","-c:v","mpeg4",path});
        return QUrl::fromLocalFile(path);
    }
    Q_INVOKABLE QUrl filmSourceCopy() {
        const auto path=sandbox.filePath("film-metadata.mp4");
        if(!QFileInfo::exists(path)&&!QFile::copy(sandbox.filePath("有声.mp4"),path))
            qFatal("Cannot create film source fixture");
        return QUrl::fromLocalFile(path);
    }
    Q_INVOKABLE bool changeFilmFileTime() {
        QFile f(filmSourceCopy().toLocalFile());
        const auto old=QFileInfo(f).lastModified();
        return f.open(QIODevice::ReadWrite)&&f.setFileTime(old.addSecs(-60),QFileDevice::FileModificationTime);
    }
    Q_INVOKABLE QVariantList journeyMoreVideos(int count) {
        QVariantList urls;
        const auto source=sandbox.filePath("有声.mp4");
        for(int i=0;i<qBound(0,count,32);++i){
            const auto target=sandbox.filePath(QString("更多素材-%1.mp4").arg(i));
            if(!QFileInfo::exists(target) && !QFile::copy(source,target)) qFatal("Could not copy synthetic fixture");
            urls<<QUrl::fromLocalFile(target);
        }
        return urls;
    }
    Q_INVOKABLE QVariantMap journeyProbeOutput() {
        QProcess p;
        p.start("ffprobe",{"-v","error","-show_format","-show_streams","-of","json",sandbox.filePath("工作流导出.mp4")});
        if(!p.waitForFinished(15000)||p.exitCode()!=0)return {};
        return QJsonDocument::fromJson(p.readAllStandardOutput()).object().toVariantMap();
    }
    Q_INVOKABLE QUrl journeyOutput() { return QUrl::fromLocalFile(sandbox.filePath("工作流导出.mp4")); }
    // Test-only observation of the fixture export. No caller-supplied path.
    Q_INVOKABLE QVariantMap journeyOutputFingerprint() const {
        QFile f(sandbox.filePath("工作流导出.mp4"));
        if (!f.open(QIODevice::ReadOnly) || f.size() <= 0) return {};
        QCryptographicHash hash(QCryptographicHash::Sha256);
        if (!hash.addData(&f)) return {};
        return {{"sha256",QString::fromLatin1(hash.result().toHex())},
                {"bytes",f.size()},{"mtimeMs",QFileInfo(f).lastModified().toMSecsSinceEpoch()}};
    }
    // Isolated test library only. Simulate a second writer before validation or just before commit.
    // Synthetic projects in this fixture's QTemporaryDir only. Inject the precise
    // durable-step boundary, not a prepared "success" reply or a production bypass.
    Q_INVOKABLE void armProjectBoundary(const QString &pid,const QString &mode) {
        injectedProjectBoundary=false;
        auto tick=new QTimer(this);
        auto turns=std::make_shared<int>(0);
        connect(tick,&QTimer::timeout,this,[this,pid,mode,tick,turns] {
            if (++*turns>5000) {tick->stop();tick->deleteLater();return;}
            Store isolated(sandbox.path());
            for (const auto &entry:isolated.list("jobs")) {
                auto job=entry.toObject();const auto list=job.value("commands").toArray();
                if (job.value("projectId")!=pid || job.value("stage")!="execute" || job.value("status")!="running" ||
                    list.size()!=1 || job.value("localProjectCommand").toObject().value("type")!="trashProject") continue;
                // This test inspects the stored job *before* the finalization receipt, not only the transcript.
                if (!job.value("reply").toString().isEmpty()) continue;
                const auto id=job.value("id").toString(),step=id+"/"+list.first().toObject().value("stepId").toString();
                if (mode=="oldAck" && job.value("index").toInt()==0 && !isolated.applied(step)) {
                    isolated.markApplied(step);
                } else if (job.value("index").toInt()==1 && isolated.applied("delta/"+pid+"/"+step)) {
                    if (mode=="rewindIndex") {job["index"]=0;isolated.put("jobs",id,job);}
                    else if (mode=="cancel") studio->cancelJob(id);
                    else if (mode=="laterRestore") {
                        auto doc=isolated.get("documents",pid);doc.remove("trashedAt");
                        doc["revision"]=doc.value("revision").toInteger()+1;isolated.saveDocument(doc);
                    } else continue;
                } else continue;
                injectedProjectBoundary=true;tick->stop();tick->deleteLater();return;
            }
        });
        tick->start(2);
    }
    Q_INVOKABLE bool didInjectProjectBoundary() const {return injectedProjectBoundary;}
    Q_INVOKABLE void changeTargetRevisionOn(const QString &pid, const QString &stage) {
        bumpedTargetRevision = false;
        auto timer = new QTimer(this);
        auto turn = std::make_shared<int>(0);
        const auto existing = [&] {
            QSet<QString> ids; Store store(sandbox.path());
            for (const auto &v : store.list("jobs")) ids.insert(v.toObject()["id"].toString());
            return ids;
        }();
        connect(timer, &QTimer::timeout, this, [this,timer,turn,pid,stage,existing] {
            if (++*turn>5000) {timer->stop();timer->deleteLater();return;}
            Store store(sandbox.path());
            for(const auto &v: store.list("jobs")) {
                const auto j=v.toObject();
                if (existing.contains(j["id"].toString()) || j["projectId"]!=pid || j["status"]!="running" ||
                    j["stage"]!=stage || !j["targetPilotEligible"].toBool()) continue;
                auto doc=store.get("documents",pid);
                qInfo() << "RACE_INJECT" << stage << "index" << j.value("index").toInt() << "count" << j.value("commands").toArray().size()
                        << "snapshot" << j.value("targetSnapshotRevision") << "commit" << j.value("singleTargetRevision")
                        << "doc" << doc.value("revision") << "code" << j.value("singleTargetOutcome");
                doc["revision"]=doc.value("revision").toInteger()+1;
                store.put("documents",pid,doc);
                bumpedTargetRevision=true;timer->stop();timer->deleteLater();return;
            }
        });
        timer->start(2);
    }
    Q_INVOKABLE bool didChangeTargetRevision() const { return bumpedTargetRevision; }
    Q_INVOKABLE int targetRacePersistedVideoCount(const QString &pid) {
        Store store(sandbox.path());int n=0;
        for (const auto &v:store.get("documents",pid)["clips"].toArray()) if(v.toObject()["track"]=="video")++n;
        return n;
    }
    Q_INVOKABLE void startLogFolderCheck() {
        openedLogFolder = QUrl{};
        logSession = std::make_unique<Diagnostics::Session>(Diagnostics::logDirectory(sandbox.path()));
        QDesktopServices::setUrlHandler("file", this, "captureLogFolder");
    }
    Q_INVOKABLE bool logFolderWasOpened() const {
        return openedLogFolder == QUrl::fromLocalFile(Diagnostics::logDirectory(sandbox.path()));
    }
    Q_INVOKABLE bool projectLogContains(const QString &event, const QString &field, const QString &value) const {
        const QDir dir(Diagnostics::activeDirectory());
        for (const auto &name : dir.entryList({"AntCut-*.log"}, QDir::Files)) {
            QFile file(dir.filePath(name));
            if (!file.open(QIODevice::ReadOnly)) continue;
            while (!file.atEnd()) {
                const auto entry = QJsonDocument::fromJson(file.readLine()).object();
                const auto data = entry["data"].toObject();
                if (entry["event"] == event && data[field] == value &&
                    data["projectId"].toString() == studio->project().value("id").toString()) return true;
            }
        }
        return false;
    }
    Q_INVOKABLE void stopLogFolderCheck() {
        QDesktopServices::unsetUrlHandler("file");
        logSession.reset();
    }
    Q_INVOKABLE void setEditJobStatus(const QString &jobId, const QString &projectId, const QString &status,
                                      double progress = 0, const QString &stage = QStringLiteral("plan"), bool film = false) {
        Store store(sandbox.path());
        if (status.isEmpty()) {
            store.erase("jobHeads", jobId);
            store.erase("jobs", jobId);
        } else {
            auto job = store.get("jobHeads", jobId);
            if (job.isEmpty()) {
                job = {{"id", jobId}, {"projectId", projectId}, {"scope", projectId},
                       {"name", "剪辑状态验收"}, {"prompt", "编辑当前草稿"},
                       {"stage", "plan"},
                       {"createdAt", QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs)}};
            }
            if (film) job["filmVersion"] = 1;
            job["status"] = status;
            job["progress"] = progress;
            job["stage"] = stage;
            job["phase"] = status != "running" ? QString() : stage == "analyze" ? QStringLiteral("正在读取素材画面")
                : stage == "expertReview" ? QStringLiteral("检查成片质量") : QStringLiteral("等待模型生成剪辑计划");
            job["error"] = status == "failed" ? "模型响应超时" : QString();
            store.put("jobs", jobId, job);
            store.put("jobHeads", jobId, job);
        }
        emit studio->jobsChanged();
    }
    Q_INVOKABLE QString createDenseTimeline() {
        Store store(sandbox.path());
        auto doc = Edit::newDocument("密集时间线");
        QJsonArray clips;
        for (int i=0;i<600;++i)
            clips.append(QJsonObject{{"track","subtitle"},{"id",QString("cue-%1").arg(i)},
                {"text","合成字幕"},{"startMs",i*2000},{"durationMs",1800},{"inMs",0}});
        doc["clips"]=clips;
        store.transaction([&]{store.saveDocument(doc);});
        return doc["id"].toString();
    }
    Q_INVOKABLE void seedChatStartupHistory(int count, const QString &scope = QStringLiteral("home")) {
        Store store(sandbox.path());
        store.transaction([&] {
            for (int i = 0; i < count; ++i) {
                const auto id = QString("startup-message-%1").arg(i);
                const bool fromUser = i % 2 == 0;
                const auto text = i % 3 == 0 ? QStringLiteral("请查看这段素材。").repeated(18)
                                             : QStringLiteral("已整理项目。").repeated(i % 5 + 1);
                store.put("chat/" + scope, id, {{"id", id}, {"role", fromUser ? "user" : "assistant"},
                                           {"status", "completed"}, {"text", text}});
            }
        });
        emit studio->conversationChanged();
    }
    Q_INVOKABLE void removeChatStartupHistory(int count) {
        Store store(sandbox.path());
        store.transaction([&] {
            for (int i = 0; i < count; ++i)
                store.erase("chat/home", QString("startup-message-%1").arg(i));
        });
    }
    Q_INVOKABLE QString configureStyleCloud() {
        styleCloud = std::make_unique<SampleEndpoint>();
        styleCloud->narrative = {{"perspective","第一人称参与者"}, {"naming","按角色的动作起绰号"}};
        styleCloud->videoCaptions = fixtureCaptions;
        styleCloud->outlineRatio = 4. / 540;
        styleCloud->example = "Now paint the leaf。我们在公园散步。";
        const QString id = "sample-style-cloud";
        const auto endpoint = QString("http://127.0.0.1:%1/v1").arg(styleCloud->server.serverPort());
        if (!studio->saveConnection({{"id", id}, {"name", "风格测试服务"}, {"kind", "api"}, {"model", "style"},
                                     {"visionModel", "style"}, {"visionAuto", false}, {"endpoint", endpoint}}))
            qFatal("Could not configure reference model fixture");
        return id;
    }
    Q_INVOKABLE QString configureSingleImageCloud() {
        const auto id=configureStyleCloud();
        styleCloud->singleImageOnly=true;
        return id;
    }
    Q_INVOKABLE bool filmReceivedNarrative() const {
        return styleCloud && styleCloud->plannedNarrative && styleCloud->reviewedNarrative;
    }
    const QStringList fixtureCaptions{"First cut the paper", "Now paint the leaf", "Then add a green stem",
                                      "Show the finished craft"};
    Q_INVOKABLE QUrl captionedVideo() {
        const QString result = sandbox.filePath("风格样片.mp4");
        if (QFileInfo::exists(result)) return QUrl::fromLocalFile(result);
        const auto &captions = fixtureCaptions;
        for (qsizetype i = 0; i < captions.size(); ++i) {
            QImage frame(960, 540, QImage::Format_RGB32);
            frame.fill(QColor("#292b45"));
            QPainter painter(&frame);
            painter.setRenderHint(QPainter::Antialiasing);
            QFont font("Arial");
            font.setBold(true);
            font.setPixelSize(51);
            painter.setFont(font);
            QPainterPath text;
            text.addText(0, 0, font, captions[i]);
            const QRectF bounds = text.boundingRect();
            text.translate(frame.width() * .66 - bounds.center().x(), frame.height() * .77 - bounds.center().y());
            painter.setPen(QPen(QColor("#783566"), 8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            painter.drawPath(text);
            painter.setPen(Qt::NoPen);
            painter.setBrush(QColor("#ffe063"));
            painter.drawPath(text);
            painter.end();
            if (!frame.save(sandbox.filePath(QString("style%1.png").arg(i))))
                qFatal("Could not write reference-video frame");
        }
        ffmpeg({"-framerate", "1/2", "-i", sandbox.filePath("style%d.png"), "-vf", "fps=24",
                "-c:v", "libx264", "-pix_fmt", "yuv420p", result});
        return QUrl::fromLocalFile(result);
    }
    Q_INVOKABLE QVariantList binImages(int count) {
        QVariantList urls;
        for (int i = 0; i < count; ++i) {
            const auto path = sandbox.filePath(QString("批量素材-%1.png").arg(i, 2, 10, QChar('0')));
            if (!QFileInfo::exists(path) && !QFile::copy(sandbox.filePath("图片.png"), path))
                qFatal("Could not build the batch import fixture");
            urls.append(QUrl::fromLocalFile(path));
        }
        return urls;
    }
    Q_INVOKABLE QUrl referenceFixture(bool voice) const {
        const QString line = QStringLiteral("今天天气很好，我们在公园散步，听见了树上的鸟叫。");
        const auto text = sandbox.filePath("参考录音.txt");
        QFile transcript(text);
        if (!transcript.open(QIODevice::WriteOnly) || transcript.write(line.toUtf8()) < 0)
            qFatal("Could not write reference transcript");
        transcript.close();
        if (!voice) return QUrl::fromLocalFile(text);
        const auto audio = sandbox.filePath("参考录音.aiff");
        if (!QFileInfo::exists(audio) && runFixtureTool("/usr/bin/say", {"-v","Tingting","-o", audio, line}) != 0)
            qFatal("Could not create spoken reference fixture");
        return QUrl::fromLocalFile(audio);
    }
    Q_INVOKABLE int previewWidth() const { return media->previewSize().width(); }
    Q_INVOKABLE void pinch(QQuickItem *viewport, double magnification) {
        const QPointF scene = viewport->mapToScene(QPointF(viewport->width() * .6, viewport->height() / 2));
        const QPointF global = viewport->window()->mapToGlobal(scene.toPoint());
        static const QPointingDevice pad("Pinch fixture", 372, QInputDevice::DeviceType::TouchPad,
                                         QPointingDevice::PointerType::Finger,
                                         QInputDevice::Capability::Position, 2, 0);
        for (const auto type : {Qt::BeginNativeGesture, Qt::ZoomNativeGesture, Qt::EndNativeGesture}) {
            QNativeGestureEvent event(type, &pad, 2, scene, scene, global,
                                      type == Qt::ZoomNativeGesture ? magnification : 0, {});
            QCoreApplication::sendEvent(viewport->window(), &event);
        }
    }
    Q_INVOKABLE bool previewHasTopCaption() const { return yellowOnTop(media->previewFrame()); }
    Q_INVOKABLE QVariantMap learnedPreviewStats() const { return portraitCaptionStats(media->previewFrame()); }
    Q_INVOKABLE QUrl learnedPortraitOutput() const { return QUrl::fromLocalFile(sandbox.filePath("竖屏风格验收.mp4")); }
    Q_INVOKABLE QVariantMap learnedExportStats() const {
        QProcess decoder;
        decoder.start("ffmpeg", {"-v","error","-ss","0.5","-i",learnedPortraitOutput().toLocalFile(),
                                 "-frames:v","1","-f","image2pipe","-vcodec","png","-"});
        if (!decoder.waitForFinished(10000) || decoder.exitCode() != 0) return {};
        return portraitCaptionStats(QImage::fromData(decoder.readAllStandardOutput(), "PNG"));
    }
    Q_INVOKABLE void insertMotionFixture(int index) {
        const auto doc = QJsonObject::fromVariantMap(studio->project());
        const QString title = QStringLiteral("卡片 %1").arg(index);
        const QJsonObject command{{"atMs", 0}, {"durationMs",1200},
            {"motion", QJsonObject{{"mode","insert"},{"kind","bars"},{"title",title},
                                   {"unit","分"},{"items",QJsonArray{QJsonObject{{"label","A"},{"value",index}},
                                                                    QJsonObject{{"label",title},{"value",index+2}}}},{"theme",index == 1 ? "playful" : "technical"}}}};
        auto asset = MotionGraphics::placeholder(doc, MotionGraphics::plan(doc, command), QStringLiteral("test-motion-%1").arg(index));
        const auto path = sandbox.filePath(QStringLiteral("motion-%1.mp4").arg(index));
        if (!QFile::copy(sandbox.filePath("无声.mp4"), path)) qFatal("Cannot copy motion fixture");
        asset["path"] = path;
        studio->perform("placeMotionClip", QVariantMap{{"command",command.toVariantMap()},{"asset",asset.toVariantMap()}});
    }
    Q_INVOKABLE QUrl outputFile() const { return QUrl::fromLocalFile(sandbox.filePath("字幕验收.mp4")); }
    Q_INVOKABLE bool exportHasTopCaption() const {
        QProcess decoder;
        decoder.start("ffmpeg", {"-v","error","-ss","0.5","-i",outputFile().toLocalFile(),
                                 "-frames:v","1","-f","image2pipe","-vcodec","png","-"});
        if (!decoder.waitForFinished(10000) || decoder.exitCode() != 0) return false;
        return yellowOnTop(QImage::fromData(decoder.readAllStandardOutput(), "PNG"));
    }
    Q_INVOKABLE void enterText(QQuickItem *input, const QString &text) {
        QInputMethodEvent event;
        event.setCommitString(text);
        QCoreApplication::sendEvent(input, &event);
    }
    Q_INVOKABLE void confirm(QQuickItem *input, int modifiers = Qt::NoModifier) {
        const auto keys = Qt::KeyboardModifiers::fromInt(modifiers);
        QKeyEvent press(QEvent::KeyPress, Qt::Key_Return, keys, "\r");
        QKeyEvent release(QEvent::KeyRelease, Qt::Key_Return, keys, "\r");
        QCoreApplication::sendEvent(input->window(), &press);
        QCoreApplication::sendEvent(input->window(), &release);
    }

  public slots:
    void captureLogFolder(const QUrl &url) { openedLogFolder = url; }

    void applicationAvailable() {
        QCoreApplication::setOrganizationName("AntInspectorFlowTest");
        QCoreApplication::setApplicationName("inspector-ui");
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, sandbox.path());
        QQuickStyle::setStyle("Basic");
        registerMediaTypes();
    }

    void qmlEngineAvailable(QQmlEngine *engine) {
        if (!sandbox.isValid()) qFatal("Temporary inspector library is unavailable");
        const QString video = sandbox.filePath("有声.mp4");
        const QString silent = sandbox.filePath("无声.mp4");
        const QString still = sandbox.filePath("图片.png");
        const QString audio = sandbox.filePath("音频.wav");
        const QString portrait = sandbox.filePath("竖屏预览.mp4");
        const auto codec = QStringLiteral("mpeg4");
        ffmpeg({"-f","lavfi","-i","testsrc2=size=192x108:rate=25:duration=2.4",
                "-f","lavfi","-i","sine=frequency=440:duration=2.4",
                "-c:v",codec,"-c:a","aac","-shortest", video});
        ffmpeg({"-i", video, "-an","-c:v","copy", silent});
        ffmpeg({"-i", video, "-vn","-t","2.4","-c:a","pcm_s16le", audio});
        ffmpeg({"-f","lavfi","-i","testsrc2=size=144x256:rate=25:duration=2.4",
                "-c:v",codec,"-pix_fmt","yuv420p",portrait});
        QImage image(192, 108, QImage::Format_RGB32);
        image.fill(QColor("#408DA6"));
        if (!image.save(still)) qFatal("Could not write the local test image");
        QVariantList urls;
        for (const auto &file : {video, silent, still, audio})
            urls << QUrl::fromLocalFile(file);

        // Explicit isolated native pending-proposal fixture, generated by
        // pending_proposal_flow --fixture. Never open a real user library.
        const auto fixtureJSON=qEnvironmentVariable("ANTCUT_PENDING_FIXTURE_JSON");
        if(!fixtureJSON.isEmpty()){
            QFile f(fixtureJSON);
            if(!QFileInfo(f).isAbsolute()||!f.open(QIODevice::ReadOnly)||f.size()>16384)qFatal("Pending fixture metadata unavailable");
            const auto m=QJsonDocument::fromJson(f.readAll()).object();
            const auto root=QFileInfo(m["root"].toString()).canonicalFilePath();
            const auto temp=QFileInfo(QDir::tempPath()).canonicalFilePath();
            const auto parent=QFileInfo(QDir(root).absolutePath());const auto scratchRoot=QFileInfo(parent.absolutePath()).canonicalFilePath();
            if(m["marker"]!="antcut-pending-fixture-v1"||root.isEmpty()||temp.isEmpty()||
                !root.startsWith(temp+"/")||QFileInfo(root).fileName()!="studio"||
                !QFileInfo(scratchRoot).fileName().startsWith("pending_proposal_flow-")||
                !QFileInfo(QDir(root).filePath("library.sqlite3")).isFile())qFatal("Invalid isolated pending fixture root");
            Store check(root,Store::Access::ReadOnly);
            const auto pid=m["projectId"].toString(),proposal=m["proposalId"].toString();
            const auto doc=check.get("documents",pid),r=check.get("typedProposalPreviews",proposal);
            if(doc["name"]!="explicit preview confirmation"||doc["clips"].toArray().size()!=4||doc["assets"].toArray().size()!=4||
                r["state"]!="pending"||r["projectId"]!=pid||r["jobId"]!=m["jobId"])qFatal("Pending fixture not synthetic");
            for(auto v:doc["assets"].toArray()){
                const auto path=QFileInfo(v.toObject()["path"].toString()).canonicalFilePath();
                if(!path.startsWith(scratchRoot+"/media/")||!QStringList{"red.mp4","blue.mp4","green.mp4","yellow.mp4"}.contains(QFileInfo(path).fileName()))
                    qFatal("Unexpected pending fixture media");
            }
            pendingFixtureRoot=root;pendingFixtureProject=pid;pendingFixtureId=proposal;
        }
        const auto dialogueJSON=qEnvironmentVariable("ANTCUT_DIALOGUE_FIXTURE_JSON");
        if(!dialogueJSON.isEmpty()){
            if(!pendingFixtureRoot.isEmpty())qFatal("Do not mix isolated fixture kinds");
            QFile f(dialogueJSON);
            if(!QFileInfo(f).isAbsolute()||!f.open(QIODevice::ReadOnly)||f.size()>16384)qFatal("Dialogue fixture metadata unavailable");
            const auto m=QJsonDocument::fromJson(f.readAll()).object();
            const auto root=QFileInfo(m["root"].toString()).canonicalFilePath();
            const auto temp=QFileInfo(QDir::tempPath()).canonicalFilePath();
            const auto scratch=QFileInfo(QFileInfo(root).absolutePath()).canonicalFilePath();
            if(m["marker"]!="antcut-dialogue-fixture-v1"||root.isEmpty()||temp.isEmpty()||
                !root.startsWith(temp+"/")||QFileInfo(root).fileName()!="studio"||
                !QFileInfo(scratch).fileName().startsWith("creative_authority_flow-")||
                !QFileInfo(QDir(root).filePath("library.sqlite3")).isFile())qFatal("Invalid isolated dialogue fixture root");
            Store check(root,Store::Access::ReadOnly);
            const auto pid=m["projectId"].toString(),query=m["queryJobId"].toString(),question=m["questionJobId"].toString();
            const auto doc=check.get("documents",pid),q=check.get("jobs",query),a=check.get("jobs",question);
            if(doc["name"]!="real current-state read only"||doc["clips"].toArray().size()!=4||doc["assets"].toArray().size()!=4||
                q["projectId"]!=pid||a["projectId"]!=pid||q["status"]!="completed"||!q["typedReadOnlyAnswer"].toBool()||
                a["status"]!="awaiting_input"||a["needsInputQuestion"].toString().isEmpty()||
                !check.applied("dialogue-terminal/"+query)||!check.applied("dialogue-terminal/"+question))qFatal("Dialogue fixture not synthetic");
            for(auto v:doc["assets"].toArray()){
                const auto path=QFileInfo(v.toObject()["path"].toString()).canonicalFilePath();
                if(!path.startsWith(scratch+"/media/")||!QStringList{"observed-red.mp4","observed-blue.mp4","observed-green.mp4","observed-yellow.mp4"}.contains(QFileInfo(path).fileName()))
                    qFatal("Unexpected dialogue fixture media");
            }
            dialogueFixtureRoot=root;dialogueFixtureProject=pid;dialogueQuestionJob=question;dialogueQueryJob=query;
        }
        media = std::make_unique<MediaEngine>();
        const auto fixtureRoot=!dialogueFixtureRoot.isEmpty()?dialogueFixtureRoot:pendingFixtureRoot;
        const auto fixtureProject=!dialogueFixtureProject.isEmpty()?dialogueFixtureProject:pendingFixtureProject;
        studio = std::make_unique<Studio>(fixtureRoot.isEmpty()?sandbox.path():fixtureRoot,media.get());
        if(!fixtureProject.isEmpty())studio->openProject(fixtureProject);
        if(!dialogueFixtureProject.isEmpty())studio->resumeAfterOpen();
        auto context = engine->rootContext();
        context->setContextProperty("testFixtureProjectId",fixtureProject);
        context->setContextProperty("testFixtureProposalId",pendingFixtureId);
        context->setContextProperty("testFixtureQuestionJobId",dialogueQuestionJob);
        context->setContextProperty("testFixtureQueryJobId",dialogueQueryJob);
        context->setContextProperty("media", media.get());
        context->setContextProperty("studio", studio.get());
        context->setContextProperty("nativePlaybackAvailable", QGuiApplication::platformName() == "cocoa");
        context->setContextProperty("fixtureFiles", urls);
        context->setContextProperty("motionRuntimeAvailable", !qEnvironmentVariableIsEmpty("ANT_MOTION_RUNTIME"));
        context->setContextProperty("portraitPreviewFixture", QUrl::fromLocalFile(portrait));
        context->setContextProperty("asrPreviewFixture", qEnvironmentVariableIsEmpty("ANTCUT_ASR_UI_SAMPLE")
            ? QUrl{} : QUrl::fromLocalFile(qEnvironmentVariable("ANTCUT_ASR_UI_SAMPLE")));
        QUrl spokenVideo;
        const auto sample = qEnvironmentVariable("ANTCUT_ASR_UI_SAMPLE");
        if (!sample.isEmpty()) {
            const auto path = sandbox.filePath("视频原声.mp4");
            ffmpeg({"-f", "lavfi", "-i", "color=size=192x108:rate=25", "-i", sample,
                    "-c:v", codec, "-c:a", "aac", "-shortest", path});
            spokenVideo = QUrl::fromLocalFile(path);
        }
        context->setContextProperty("spokenVideoFixture", spokenVideo);
        context->setContextProperty("inspectorFixture", this);
        context->setContextProperty("captureDirectory", qEnvironmentVariable("ANTCUT_INSPECTOR_SCREENSHOTS"));
    }
};
QUICK_TEST_MAIN_WITH_SETUP(inspector_ui, InspectorTest)
#include "driver.moc"
