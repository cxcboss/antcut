import QtQuick
import "JobState.js" as JobState

LabelText {
    required property var job
    visible: !!text
    text: JobState.label(job)
    color: {
        if (text === "处理中") return Theme.accent
        if (text === "已完成") return Theme.success
        if (text === "失败") return Theme.danger
        if (text === "已暂停" || JobState.isPartial(job)) return Theme.warning
        return Theme.secondary
    }
    font.pixelSize: 11
    Accessible.role: Accessible.StaticText
    Accessible.name: text
}
