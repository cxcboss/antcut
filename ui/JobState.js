.pragma library

const labels = {
    queued: "排队中", pending: "排队中", running: "处理中", paused: "已暂停",
    done: "已完成", completed: "已完成", failed: "失败", error: "失败",
    cancelled: "已取消", canceled: "已取消", stopped: "已取消"
}

function label(status) {
    return labels[status] || ""
}

function isProjectEdit(job) {
    return !!job.projectId && !job.manager && !job.analysisOnly && !job.nameFromContent && job.scope !== "export"
}

function priority(status) {
    return ({running: 3, queued: 2, pending: 2, paused: 1})[status] || 0
}
