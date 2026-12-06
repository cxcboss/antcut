#include "analysisinput.h"
#include "editplan.h"

bool usesSourceLibrary(const QJsonObject &job, bool hasTimelinePicture) {
    const auto prompt = job["prompt"].toString();
    if (job["nameFromContent"].toBool() || job["manualContinuation"].toBool() ||
        prompt.contains("只看时间线") || prompt.contains("只用时间线") || prompt.contains("不要用素材库"))
        return false;
    if (prompt.contains("素材库") || prompt.contains("从素材里") || prompt.contains("选材") ||
        prompt.contains("可用素材") || prompt.contains("挑素材")) return true;
    if (hasTimelinePicture)
        return EditPlan::montage(prompt) && !prompt.contains("当前时间线") &&
            !prompt.contains("选中的") && !prompt.contains("当前视频") && !prompt.contains("这段视频");
    static const QRegularExpression sourceWork(QStringLiteral(
        R"(素材|画面|镜头|短片|短视频|高光|成片|剪辑|混剪|挑片|选片|配音|旁白|解说)"));
    return EditPlan::montage(prompt) || sourceWork.match(prompt).hasMatch();
}
