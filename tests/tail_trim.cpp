#include "studio.h"
#include "media/mediaengine.h"
#include "core/diagnostics.h"
#include "common.h"
#include <QGuiApplication>
#include <QTemporaryDir>
#include <QProcess>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QQuickItem>
#include <QFile>
#include <QDir>
#include <QQmlContext>
#include <QStandardPaths>
#include <QTest>
#include <QSignalSpy>
#include <QJsonObject>

int main(int argc, char **argv) {
    QGuiApplication app(argc, argv);
    registerMediaTypes();
    QTemporaryDir dir;
    if (!dir.isValid()) return 1;
    if (QStandardPaths::findExecutable("ffmpeg").isEmpty() || QStandardPaths::findExecutable("ffprobe").isEmpty()) return 77;
    Diagnostics::Session logs(dir.filePath("logs"));
    try {
        const auto path = dir.filePath("合成.mp4");
        require(QProcess::execute("ffmpeg", {"-v","error","-f","lavfi","-i","testsrc2=size=160x90:rate=30:duration=24",
            "-an","-c:v","libx264",path}) == 0, "fixture");
        const auto data = dir.filePath("store");
        QString id, first, second, last, caption;
        auto clip = [](Studio &s, const QString &key) {
            for (const auto &row : s.project().value("clips").toList())
                if (row.toMap().value("id") == key) return row.toMap();
            return QVariantMap{};
        };
        {
            MediaEngine media;
            Studio s(data, &media);
            s.newProject("缩尾");
            id = s.projectId();
            s.importUrls({QUrl::fromLocalFile(path)});
            for (int i=0; i<500 && (s.timelineClips().isEmpty() || s.busy()); ++i) QTest::qWait(20);
            require(s.timelineClips().size()==1, "import: "+s.error());
            const auto asset = s.project()["assets"].toList().first().toMap()["id"];
            QVariantList segments;
            for (int in : {0,9000,17000})
                segments.append(QVariantMap{{"assetId",asset},{"inMs",in},{"durationMs",in==17000?3000:2000}});
            s.perform("assembleVideo", {{"segments",segments}});
            const auto clips = s.project()["clips"].toList();
            require(clips.size()==3, "assemble: "+s.error());
            first=clips[0].toMap()["id"].toString();
            second=clips[1].toMap()["id"].toString();
            last=clips[2].toMap()["id"].toString();
            s.perform("subtitle", {{"text","合成初稿"},{"startMs",200},{"durationMs",1000}});
            caption=s.project()["clips"].toList().last().toMap()["id"].toString();
            s.perform("subtitle", {{"clipId",caption},{"text","保留这行"}});
            s.perform("trim", {{"clipId",first},{"durationMs",1800}});
            s.goHome();
        }
        {
            MediaEngine media;
            Studio s(data, &media);
            s.openProject(id);
            require(clip(s,first)["durationMs"]==1800 && clip(s,caption)["text"]=="保留这行","manual reopen");
            s.setSelectedClipId(second);
            const auto before=s.project();
            require(s.previewTailTrim(-500).isEmpty() && s.previewTailTrim(2000).isEmpty(),"range");
            auto token = [&]() {
                const auto key=s.previewTailTrim(500)["token"].toString();
                require(!key.isEmpty(),"preview: "+s.error());
                return key;
            };
            const auto cancelled=token();
            s.cancelTailTrim(cancelled);
            s.applyTailTrim(cancelled);
            const auto switched=token();
            s.goHome();
            s.openProject(id);
            s.setSelectedClipId(second);
            s.applyTailTrim(switched);
            require(s.project()["revision"]==before["revision"],"switch or cancel wrote");
            QQmlApplicationEngine engine;
            engine.rootContext()->setContextProperty("studio",&s);
            engine.rootContext()->setContextProperty("media",&media);
            engine.load(QUrl("qrc:/ui/Main.qml"));
            require(!engine.rootObjects().isEmpty(),"main window");
            auto window=qobject_cast<QQuickWindow*>(engine.rootObjects().first());
            require(window,"window");
            QTest::qWait(500);
            auto panel=window->findChild<QQuickItem*>("tailTrimPanel");
            require(panel && panel->isVisible(),"tail panel");
            auto click=[&](const char *name) {
                QQuickItem *button=nullptr;
                for (auto item : window->findChildren<QQuickItem*>(name))
                    if (item->isVisible()) button=item;
                require(button && button->isVisible() && button->isEnabled(),name);
                const auto point=button->mapToScene(button->boundingRect().center()).toPoint();
                QTest::mouseClick(window,Qt::LeftButton,Qt::NoModifier,point);
                QTest::qWait(100);
            };
            click("previewTailTrim");
            const auto key=panel->property("proposal").toMap()["token"].toString();
            require(!key.isEmpty() && s.project()["clips"]==before["clips"],"QML preview");
            click("applyTailTrim");
            s.applyTailTrim(key);
            require(clip(s,second)["durationMs"]==1500 && clip(s,last)["startMs"]==4000 &&
                    s.project()["revision"].toInt()==before["revision"].toInt()+1,"first apply: "+s.error());
            s.undo();
            require(clip(s,second)["durationMs"]==2000,"undo inspector");
            auto draft=window->findChild<QQuickItem*>("assistantDraft");
            auto review=window->findChild<QQuickItem*>("chatTailTrim");
            require(draft && draft->isVisible() && review,"project chat");
            auto send=[&](const QString &input) {
                draft->setProperty("text",input);
                QTest::qWait(80);
                click("assistantSend");
            };
            const auto messages=s.messages().size();
            const auto baseline=s.project()["revision"];
            s.setSelectedClipId(first);
            for (const auto &bad : {"把第二个镜头缩短一点","把第二个镜头缩短半秒，再删除字幕",
                                    "不要把第二个镜头缩短半秒","第九个镜头缩短半秒","第二个镜头延长半秒"}) {
                send(bad);
                require(!review->isVisible() && s.messages().size()==messages && s.project()["revision"]==baseline,
                        QString("unexpected edit: ")+bad);
            }
            const QString request="把第二个镜头缩短半秒，其他地方不要动。";
            send("选中的镜头缩短到半秒");
            require(review->isVisible() && review->property("proposal").toMap()["after"]==500,"absolute length");
            click("cancelChatTailTrim");
            send("当前镜头缩短500毫秒");
            require(review->isVisible() && review->property("proposal").toMap()["after"]==1300,"relative length");
            click("cancelChatTailTrim");
            send(request);
            require(review->isVisible() && review->property("proposal").toMap()["ordinal"]==2,"chat preview: "+s.error());
            click("cancelChatTailTrim");
            require(!review->isVisible() && draft->property("text")==request,"cancel preserves draft");
            send("再把选中的片段缩短 0.2 秒，别动其他镜头");
            require(review->isVisible() && review->property("proposal").toMap()["after"]==1600 &&
                    review->property("proposal").toMap()["ordinal"]==1,"protect other shots");
            click("cancelChatTailTrim");
            send(request);
            const auto expired=review->property("proposal").toMap()["token"].toString();
            draft->setProperty("text","改一下");
            draft->setProperty("text",request);
            s.applyTailTrim(expired);
            require(!review->isVisible() && s.project()["revision"]==baseline,"edited prompt revived");
            send(request);
            require(s.project()["revision"]==baseline && s.messages().size()==messages,"preview wrote");
            click("applyChatTailTrim");
            require(clip(s,second)["durationMs"]==1500 && clip(s,first)["durationMs"]==1800 &&
                    s.messages().size()==messages+2 && draft->property("text").toString().isEmpty(),"chat apply: "+s.error());
            s.setSelectedClipId(last);
            send("最后一个镜头缩短半秒");
            const auto stale=review->property("proposal").toMap()["token"].toString();
            require(!stale.isEmpty(),"chat stale preview");
            s.perform("subtitle",{{"clipId",caption},{"text","这行仍由我改"}});
            s.applyTailTrim(stale);
            require(!review->isVisible() && clip(s,last)["durationMs"]==3000 && s.messages().size()==messages+2,"stale");
            s.setSelectedClipId(last);
            draft->setProperty("text","最后一个镜头缩短0.5秒，保留我改的第一句字幕");
            draft->forceActiveFocus();
            QTest::keyClick(window,Qt::Key_Return);
            QTest::qWait(120);
            require(review->isVisible() && review->property("proposal").toMap()["ordinal"]==3,"second preview");
            click("applyChatTailTrim");
            require(clip(s,last)["durationMs"]==2500 && s.messages().size()==messages+4,"second apply");
            s.goHome();
        }
        {
            MediaEngine media;
            Studio s(data, &media);
            s.openProject(id);
            require(clip(s,last)["durationMs"]==2500 && s.draft().isEmpty(),"reopen");
            int localTurns=0;
            for (const auto &entry : s.messages())
                if (entry.toMap()["role"]=="user" && entry.toMap()["text"].toString().contains("缩短")) ++localTurns;
            require(localTurns==2,"chat history after reopen");
            const auto output=dir.filePath("缩尾.mp4");
            QSignalSpy finished(&media,&MediaEngine::exportFinished);
            media.exportProject(QJsonObject::fromVariantMap(s.project()),output);
            require(!finished.isEmpty() || finished.wait(20000),"export timeout");
            require(finished.first()[1].toString().isEmpty(),"export: "+finished.first()[1].toString());
            QProcess probe;
            probe.start("ffprobe",{"-v","error","-select_streams","v:0","-count_frames","-show_entries",
                "stream=nb_read_frames","-of","csv=p=0",output});
            require(probe.waitForFinished(10000) && probe.exitCode()==0 &&
                    probe.readAllStandardOutput().trimmed()=="195","expected 195 decoded frames");
            s.undo();
            require(clip(s,last)["durationMs"]==3000 && clip(s,second)["durationMs"]==1500 &&
                    clip(s,first)["durationMs"]==1800 && clip(s,caption)["text"]=="这行仍由我改","undo");
            s.redo();
            require(clip(s,last)["durationMs"]==2500,"redo");
            s.setSelectedClipId(last);
            const auto prior=s.previewTailTrim(500)["token"].toString();
            require(!prior.isEmpty(),"prior preview");
            s.undo();
            s.redo();
            s.setSelectedClipId(last);
            s.applyTailTrim(prior);
            require(clip(s,last)["durationMs"]==2500,"stale after undo redo");
            s.undo();
            s.perform("subtitle",{{"clipId",caption},{"text","新分支"}});
            s.redo();
            require(clip(s,last)["durationMs"]==3000 && clip(s,caption)["text"]=="新分支","fork");
            s.setSelectedClipId(last);
            const auto lost=s.previewTailTrim(500)["token"].toString();
            require(!lost.isEmpty() && QFile::rename(path,path+".moved"),"move fixture");
            s.applyTailTrim(lost);
            require(clip(s,last)["durationMs"]==3000,"missing source");
        }
        {
            const auto voiced=dir.filePath("讲解.mp4");
            require(QProcess::execute("ffmpeg",{"-v","error","-i",path+".moved","-f","lavfi","-i",
                "sine=frequency=440:duration=2","-t","2","-c:v","copy","-c:a","aac",voiced})==0,"audio fixture");
            MediaEngine media;
            Studio s(data,&media);
            s.newProject("原声保护");
            s.importUrls({QUrl::fromLocalFile(voiced)});
            for (int i=0; i<500 && (s.timelineClips().isEmpty() || s.busy()); ++i) QTest::qWait(20);
            const auto clips=s.project()["clips"].toList();
            require(clips.size()==1,"audio import");
            s.setSelectedClipId(clips.first().toMap()["id"].toString());
            require(s.previewTailTrim(500).isEmpty() && s.project()["clips"].toList()==clips,"attached audio");
        }
        QDir logDir(dir.filePath("logs"));
        const auto files=logDir.entryList({"*.log"},QDir::Files);
        require(files.size()==1,"log count");
        QFile log(logDir.filePath(files.first()));
        require(log.open(QIODevice::ReadOnly),"log");
        const auto bytes=log.readAll();
        require(bytes.contains("edit.tail_request") && bytes.contains("edit.tail_preview") && bytes.contains("edit.tail_cancelled") &&
                bytes.contains("edit.tail_apply") && bytes.contains("preview_expired") &&
                bytes.contains("trim_out_of_bounds") && bytes.contains("trim_source_changed") && bytes.contains("trim_unsupported") &&
                bytes.contains("\"result\":\"saved\""),"log evidence");
        return 0;
    } catch (const std::exception &e) {
        qCritical("%s",e.what());
        return 1;
    }
}
