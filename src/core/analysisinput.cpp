#include "analysisinput.h"
#include "editplan.h"
#include <QUrl>

bool officialVisionModel(const QJsonObject &connection) {
    if (connection["kind"] != "api") return false;
    static const QSet<QString> hosts{"api.xiaomimimo.com", "token-plan-cn.xiaomimimo.com", "token-plan-sgp.xiaomimimo.com",
                                     "token-plan-ams.xiaomimimo.com"};
    static const QSet<QString> models{"mimo-v2.6-flash", "mimo-v2.6-pro", "mimo-v2.6-pro-ultraspeed"};
    const QUrl endpoint(connection["endpoint"].toString());
    return endpoint.scheme() == "https" && hosts.contains(endpoint.host().toLower()) &&
        models.contains(connection["model"].toString().toLower());
}

bool usesSourceLibrary(const QJsonObject &job, bool hasTimelinePicture) {
    const auto prompt = job["prompt"].toString();
    if (job["nameFromContent"].toBool() || job["manualContinuation"].toBool() ||
        prompt.contains("只看时间线") || prompt.contains("只用时间线") || prompt.contains("不要用素材库"))
        return false;
    if (prompt.contains("素材库") || prompt.contains("从素材里") || prompt.contains("选材") ||
        prompt.contains("可用素材") || prompt.contains("挑素材")) return true;
    if (hasTimelinePicture)
        return (job["sourceStudy"].toBool() || EditPlan::montage(prompt)) && !prompt.contains("当前时间线") &&
            !prompt.contains("选中的") && !prompt.contains("当前视频") && !prompt.contains("这段视频");
    static const QRegularExpression sourceWork(QStringLiteral(
        R"(素材|画面|镜头|短片|短视频|高光|成片|剪辑|混剪|挑片|选片|配音|旁白|解说)"));
    return job["sourceStudy"].toBool() || EditPlan::montage(prompt) || sourceWork.match(prompt).hasMatch();
}
