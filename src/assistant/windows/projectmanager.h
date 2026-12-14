#pragma once
#include "antcut_target.h"
#include <QJsonArray>
#include <QJsonObject>
#include "../../core/localprojectintent.h"

namespace WindowsLocalPlan {
// Called only for the shared Rust classifier's PROJECT_MANAGER tag. Never fall
// through to clip edits, inferred exports, or destructive permanent deletion.
inline QJsonObject scopedProjectPlan(const QString &request, const QJsonObject &context) {
    const auto reply = [](QJsonObject command = {}) -> QJsonObject {
        const bool ok = !command.isEmpty();
        QJsonObject result{{"commands", ok ? QJsonArray{command} : QJsonArray{}},
                           {"reply", !ok ? "请明确指定一个项目。" :
                             command["type"] == "restoreProject" ? "已生成恢复操作。" : "已生成移入最近删除操作。"},
                           {"usage", QJsonObject{{"provider","local"},{"remoteRequests",0}}}};
        // Successful management commands use the ordinary guarded host dispatcher,
        // not the single-clip authorization shape; a rejected target is terminal.
        if (!ok) result["targetResolution"] = QJsonObject{{"version",1},{"code",ANT_TARGET_UNSUPPORTED},{"anchor",0}};
        return result;
    };
    const auto library=context["library"].toObject();
    return reply(LocalProjectIntent::resolve(LocalProjectIntent::parse(request),context["project"].toObject(),
                 library["projects"].toArray(),library["trashedProjects"].toArray()));
}
} // namespace WindowsLocalPlan
