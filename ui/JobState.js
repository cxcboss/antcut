.pragma library

const labels = {
    queued: "排队中", pending: "排队中", running: "处理中", paused: "已暂停",
    done: "已完成", completed: "已完成", failed: "失败", error: "失败",
    cancelled: "已取消", canceled: "已取消", stopped: "已取消",
    awaiting_input: "待补充", awaiting_confirmation: "待确认"
}

function isReadOnlyAnswer(job) {
    return !!job && (job.status === "completed" || job.status === "done") &&
        (job.typedReadOnlyAnswer === true || job.phase === "已答复")
}

function isPartial(job) {
    return !!job && (job.status === "failed" || job.status === "error") &&
        job.outcomePartial === true
}

function label(job) {
    if (!job) return ""
    if (isReadOnlyAnswer(job)) return "已答复"
    if (isPartial(job)) return "部分已保存"
    return labels[job.status] || ""
}

// A delivered question/answer is not verified progress on an edit.
function showEditProgress(job) {
    return !!job && !isReadOnlyAnswer(job) &&
        job.status !== "awaiting_input" && job.status !== "awaiting_confirmation"
}

function isEditComplete(job) {
    return !!job && job.status === "completed" && !isReadOnlyAnswer(job)
}

function detail(job) {
    const value = job.error || job.phase || ""
    return value === label(job) ? "" : value
}

function isProjectEdit(job) {
    return !!job.projectId && !job.manager && !job.analysisOnly && !job.nameFromContent && job.scope !== "export"
}

function priority(status) {
    return ({running: 3, queued: 2, pending: 2, paused: 1})[status] || 0
}
