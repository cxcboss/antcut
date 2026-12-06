#include "studio.h"
#include "common.h"
#include "media/motiongraphics.h"
#include <QFutureWatcher>
#include <QtConcurrent>

void Studio::reviseMotionGraphic(const QString &clipId, const QVariantMap &design) {
    reviseMotionGraphics({clipId}, design);
}

void Studio::reviseMotionGraphics(const QStringList &clipIds, const QVariantMap &design) {
    safe([&] {
        guardManual();
        const auto pid=scope(), id=newId(), msg=newId();
        require(!clipIds.isEmpty() && !design.isEmpty(), "请选择动效并修改参数");
        const auto doc = db.get("documents", pid);
        QJsonArray revisions;
        for (const auto &clipId : clipIds) {
            require(!clipId.isEmpty(), "请选择有效的动效片段");
            const QJsonObject revision{{"type","createMotionGraphic"},{"clipId",clipId},
                                       {"motion",QJsonObject::fromVariantMap(design)}};
            MotionGraphics::plan(doc, revision);
            revisions.append(revision);
        }
        auto cmd = revisions.size() == 1 ? revisions.first().toObject()
            : QJsonObject{{"type","reviseMotionGraphics"},{"revisions",revisions}};
        cmd["stepId"] = newId();
        const auto label = revisions.size() == 1 ? QStringLiteral("重新渲染动效") : QStringLiteral("批量修改动效");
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
    const auto revisions = command["type"] == "reviseMotionGraphics" ? command["revisions"].toArray() : QJsonArray{command};
    QJsonArray plans;
    for (const auto &revision : revisions)
        plans.append(MotionGraphics::plan(doc,revision.toObject()));
    const auto epoch=epochs.value(id);
    const auto cancel=std::make_shared<std::atomic_bool>(false);
    motionRenders.insert(id,cancel);
    auto watcher=new QFutureWatcher<QJsonArray>(this);
    connect(watcher,&QFutureWatcherBase::finished,this,[=,this] {
        watcher->deleteLater();
        if (motionRenders.value(id)==cancel) motionRenders.remove(id);
        if (epochs.value(id)!=epoch || !activeJobs.contains(id)) return;
        try {
            const auto placements=watcher->result();
            require(db.get("documents",pid)["revision"]==doc["revision"],"时间线已变化，请重新生成动效");
            edit(pid,"placeMotionClips",{{"placements",placements}},
                 job["manualTechnical"].toBool()?"用户":"AI",id,step);
            done();
        } catch (const std::exception &e) {
            failJob(id,QString::fromUtf8(e.what()));
        }
    });
    const auto root=directory;
    watcher->setFuture(QtConcurrent::run([doc,plans,revisions,root,cancel] {
        QJsonArray placements;
        for (qsizetype index = 0; index < plans.size(); ++index) {
            require(!cancel->load(), "动效渲染已取消");
            auto asset = MotionGraphics::render(doc, plans[index].toObject(), root, cancel);
            placements.append(QJsonObject{{"command",revisions[index]},{"asset",asset}});
        }
        return placements;
    }));
}
