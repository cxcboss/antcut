#include "studio.h"
#include "common.h"
#include "media/motiongraphics.h"
#include <QFutureWatcher>
#include <QtConcurrent>

void Studio::reviseMotionGraphic(const QString &clipId, const QVariantMap &design) {
    safe([&] {
        guardManual();
        const auto pid=scope(), id=newId(), msg=newId();
        const QJsonObject cmd{{"type","createMotionGraphic"},{"clipId",clipId},
            {"motion",QJsonObject::fromVariantMap(design)},{"stepId",newId()}};
        MotionGraphics::plan(db.get("documents",pid),cmd);
        const auto label=QStringLiteral("重新渲染动效");
        recordMessage(pid,{{"id",msg},{"text",label},{"role","user"},{"status","running"},{"createdAt",nowISO()}});
        updateJob({{"id",id},{"projectId",pid},{"scope",pid},{"messageId",msg},{"prompt",label},
            {"status","queued"},{"stage","execute"},{"index",0},{"name",current["name"]},{"phase",label},
            {"connectionId","local"},{"manualTechnical",true},{"createdAt",nowISO()},{"commands",QJsonArray{cmd}}});
        pump();
    });
}

void Studio::executeMotion(const QJsonObject &job, const QJsonObject &command, const QString &step,
                           const std::function<void()> &done) {
    const auto id=job["id"].toString(), pid=job["projectId"].toString();
    const auto doc=db.get("documents",pid);
    const auto design=MotionGraphics::plan(doc,command);
    const auto epoch=epochs.value(id);
    const auto cancel=std::make_shared<std::atomic_bool>(false);
    motionRenders.insert(id,cancel);
    auto watcher=new QFutureWatcher<QJsonObject>(this);
    connect(watcher,&QFutureWatcherBase::finished,this,[=,this] {
        watcher->deleteLater();
        if (motionRenders.value(id)==cancel) motionRenders.remove(id);
        if (epochs.value(id)!=epoch || !activeJobs.contains(id)) return;
        try {
            const auto asset=watcher->result();
            require(db.get("documents",pid)["revision"]==doc["revision"],"时间线已变化，请重新生成动效");
            edit(pid,"placeMotionClip",{{"command",command},{"asset",asset}},
                 job["manualTechnical"].toBool()?"用户":"AI",id,step);
            done();
        } catch (const std::exception &e) {
            failJob(id,QString::fromUtf8(e.what()));
        }
    });
    const auto root=directory;
    watcher->setFuture(QtConcurrent::run([doc,design,root,cancel] {return MotionGraphics::render(doc,design,root,cancel);}));
}
