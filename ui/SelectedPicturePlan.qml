import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// A separate, one-shot lease. Nothing here submits the chat composer or
// shares a receipt with the recognition/legacy proposal dialogs.
AntDialog {
    id: root
    objectName: "selectedPicturePlan"
    anchors.centerIn: Overlay.overlay
    modal: true
    closePolicy: Popup.CloseOnEscape
    title: phase === "notes" ? "选择画面摘要" : phase === "disclose" ? "核对发送内容" :
        phase === "candidate" || phase === "applying" ? "核对草稿方案" : "编排本批"
    width: Math.max(0, Math.min(Theme.consentDialogMaximumWidth, Overlay.overlay.width - 32))
    height: Math.max(0, Math.min(phase === "error" ? Theme.consentDialogCompactHeight :
        Theme.consentDialogMaximumHeight, Overlay.overlay.height - 32))
    standardButtons: Dialog.NoButton

    required property string currentProject
    required property string currentGoal
    required property var ownerWindow
    required property bool ownerAvailable
    signal finishedPlan(string project, string goal, bool applied)

    property string origin: ""
    property string frozenGoal: ""
    property var revision: null
    property string cycle: ""
    property int epoch: 0
    property bool leaving: false
    property bool popupShown: false
    property bool reading: false
    property bool applied: false
    property string operation: ""
    property var view: ({})
    property var batchFiles: []
    property string boundAudio: ""
    property string boundProfile: ""
    property var route: ({})
    property var marks: ({})
    property string notesWarning: ""
    property string goalIssue: ""
    // Presentation only. Studio owns both confirmations and their
    // generation; setting checked or reloading the view cannot grant them.
    property var trackReview: ({})
    property string reviewAction: ""

    readonly property bool wavOnly: boundProfile === "wav_only_v1"
    readonly property bool paired: boundProfile === "paired_v1"
    readonly property bool audioReviewed: trackReview.audioApproved === true
    readonly property bool subtitleReviewed: trackReview.subtitleApproved === true
    readonly property bool reviewConfirmed: audioReviewed &&
        ((wavOnly && !subtitleReviewed) || (paired && subtitleReviewed))
    readonly property bool cycleActive: !!origin
    readonly property bool current: cycleActive && !leaving && !ownerLossReason()
    readonly property string phase: view.phase || ""
    readonly property var notePoints: current && phase === "notes" ? arrayOf(view.points) : []
    readonly property var noteIds: Object.keys(marks)
    readonly property bool canReviewNotes: phase === "notes" && !operation && notesForReview().length > 0
    readonly property string status: phase === "error" ? view.reason :
        operation === "apply" ? "正在应用草稿" :
        operation === "send" ? "正在生成方案" :
        operation === "notes" ? "正在核对内容" :
        operation === "local" || phase === "preparing" ? "正在本机准备" :
        phase === "notes" ? goalIssue || notesWarning :
        phase === "opening" ? "正在核对本批" : ""

    function arrayOf(value) {
        return value && typeof value === "object" && typeof value.length === "number" ? Array.from(value) : []
    }
    function integer(value, low, high) {
        return typeof value === "number" && value >= low && value <= high && Math.floor(value) === value
    }
    function textValue(value, max) {
        return typeof value === "string" && !!value.trim() && value.length <= max
    }
    function sameRoute(value) {
        return !!route.key && value.endpoint === route.endpoint && value.model === route.model
    }
    function routeValid(value) {
        return value && textValue(value.key, 512) && textValue(value.label, 512) &&
            textValue(value.endpoint, 2048) && /^https?:\/\/[^\s@?#]+$/.test(value.endpoint) &&
            textValue(value.model, 128) && !/[\u0000-\u001f\u007f-\u009f\u202a-\u202e\u2066-\u2069]/.test(value.model)
    }
    function pointId(value) { return JSON.stringify([value.source, value.ordinal]) }
    function time(ms) {
        const n = Math.floor(ms / 1000)
        return Math.floor(n / 60) + ":" + String(n % 60).padStart(2, "0") +
            "." + String(ms % 1000).padStart(3, "0")
    }
    function kindLabel(kind) {
        return ({ video: "视频", audio: "WAV", subtitle: "SRT" })[kind] || ""
    }

    function setupBatch(value) {
        const files = arrayOf(value.files), routes = arrayOf(value.routes)
        const hasSrt = value.trackProfile === "paired_v1"
        if ((!hasSrt && value.trackProfile !== "wav_only_v1") || files.length !== (hasSrt ? 4 : 3) ||
                !files.every(file => file && textValue(file.name, 512) &&
                    integer(file.durationMs, 1, file.kind === "video" ? 600000 : 120000) && !!kindLabel(file.kind)) ||
                new Set(files.map(file => file.name)).size !== files.length ||
                files.filter(file => file.kind === "video").length !== 2 ||
                files.filter(file => file.kind === "audio").length !== 1 ||
                files.filter(file => file.kind === "subtitle").length !== (hasSrt ? 1 : 0) ||
                !textValue(value.audioId, 512) || !textValue(value.audioName, 512) ||
                value.audioName !== files.find(file => file.kind === "audio").name ||
                (hasSrt ? value.subtitleName !== files.find(file => file.kind === "subtitle").name :
                    typeof value.subtitleName !== "undefined" || typeof value.captionRisk !== "undefined") ||
                routes.length > 64 || !routes.every(routeValid) || new Set(routes.map(entry => entry.key)).size !== routes.length)
            return false
        batchFiles = files
        boundAudio = value.audioId
        boundProfile = value.trackProfile
        return true
    }
    function sameBatch(value) {
        if (!boundAudio || value.trackProfile !== boundProfile || value.audioId !== boundAudio ||
                value.audioName !== batchFiles.find(file => file.kind === "audio")?.name ||
                JSON.stringify(arrayOf(value.files)) !== JSON.stringify(batchFiles)) return false
        if (wavOnly) return typeof value.subtitleName === "undefined" && typeof value.captionRisk === "undefined"
        return paired && value.subtitleName === batchFiles.find(file => file.kind === "subtitle")?.name
    }
    function clearBatch() {
        trackReview = ({})
        reviewAction = ""
        boundProfile = ""
        boundAudio = ""
        batchFiles = []
    }
    function notesValid(value) {
        const points = arrayOf(value.points)
        if (!sameRoute(value) || points.length < 2 || points.length > 1280) return false
        const videoNames = batchFiles.filter(file => file.kind === "video").map(file => file.name)
        return points.every(point => point && videoNames.includes(point.name) && textValue(point.source, 128) &&
            integer(point.ordinal, 0, 1280) && integer(point.sampleMs, 0, 600000) &&
            typeof point.summary === "string" && point.summary.length <= 120 &&
            (typeof point.localObservation === "undefined" ||
                (!point.summary && point.localObservation === observation(point)))) &&
            new Set(points.map(pointId)).size === points.length && new Set(points.map(point => point.source)).size === 2
    }
    function disclosureValid(value) {
        return sameRoute(value) && textValue(value.reviewKey, 512) && textValue(value.reviewJson, 1024 * 1024)
    }
    function validCaptionChecks(value, duration) {
        if (wavOnly) return value.captionChecks === undefined
        const checks = value.captionChecks
        if (!paired || !checks || typeof checks !== "object" || !integer(checks.length, 0, 2)) return false
        return arrayOf(checks).every((row, i) => {
            if (!row || !integer(row.cue, 1, 1000) || !integer(row.atMs, 0, duration - 1)) return false
            if (row.type === "sample") return i === 0 && Object.keys(row).length === 3
            return row.type === "difference" && i === checks.length - 1 && Object.keys(row).length === 5 &&
                integer(row.estimateMs, 0, duration - 1) && typeof row.uncertain === "boolean"
        })
    }
    function captionCheckText() {
        if (!current || !paired || phase !== "candidate") return ""
        return arrayOf(view.captionChecks).map(row => {
            const prefix = "第" + row.cue + "条 · "
            if (row.type === "sample") return prefix + time(row.atMs) + " 抽帧同文"
            return prefix + "字幕 " + time(row.atMs) + " / 配音转录 " + time(row.estimateMs) +
                (row.uncertain ? " · 转录存疑，文字不同" : " · 文字不同，待核对")
        }).join("\n")
    }
    function candidateValid(value) {
        const rows = arrayOf(value.segments)
        if (!sameBatch(value) || !sameRoute(value) || !textValue(value.candidateKey, 512) ||
                !integer(value.mutedSourceCount, 0, 2) ||
                value.sourceAudioMode !== (value.mutedSourceCount ? "selected_wav_zero_video_gain" : "selected_wav_no_extra_track") ||
                (paired && !textValue(value.captionRisk, 15)) || typeof value.sourceCaptionHint !== "string" ||
                value.sourceCaptionHint.length > 15 || rows.length < 2 || rows.length > 8) return false
        const videos = batchFiles.filter(file => file.kind === "video")
        let start = 0
        for (const row of rows) {
            if (!row || !integer(row.assetNumber, 1, 20000) || !textValue(row.assetName, 256) ||
                    row.name !== row.assetNumber + ". " + row.assetName ||
                    !integer(row.inMs, 0, 600000) || !integer(row.durationMs, 250, 30000) || row.startMs !== start ||
                    !videos.some(file => file.name === row.name && row.inMs + row.durationMs <= file.durationMs)) return false
            start += row.durationMs
        }
        const muted = new Set(rows.filter(row => row.sourceMuted).map(row => row.name))
        return validCaptionChecks(value, start) && muted.size === value.mutedSourceCount &&
            rows.every(row => row.sourceMuted === muted.has(row.name)) &&
            start === batchFiles.find(file => file.kind === "audio")?.durationMs &&
            new Set(rows.map(row => row.name)).size === 2
    }
    function syncTrackReview(next, initial) {
        if (!next || !textValue(next.generation, 128) || typeof next.audioApproved !== "boolean" ||
                typeof next.subtitleApproved !== "boolean" || (wavOnly && next.subtitleApproved)) return false
        if (initial) {
            if (next.audioApproved || next.subtitleApproved) return false
        } else if (next.generation === trackReview.generation) {
            return next.audioApproved === audioReviewed && next.subtitleApproved === subtitleReviewed
        } else if (reviewAction === "audio") {
            if (next.audioApproved === audioReviewed || next.subtitleApproved !== subtitleReviewed) return false
        } else if (paired && reviewAction === "subtitle") {
            if (next.subtitleApproved === subtitleReviewed || next.audioApproved !== audioReviewed) return false
        } else return false
        trackReview = next
        return true
    }
    function sameView(next) {
        // Repeated notifications may not replace something already displayed
        // for approval under the same phase/key.
        if (phase === "choose") return JSON.stringify(arrayOf(next.routes)) === JSON.stringify(arrayOf(view.routes))
        if (phase === "notes") return sameRoute(next) &&
            JSON.stringify(arrayOf(next.points)) === JSON.stringify(notePoints)
        if (phase === "disclose") return sameRoute(next) &&
            next.reviewKey === view.reviewKey && next.reviewJson === view.reviewJson
        if (phase === "candidate") return next.candidateKey === view.candidateKey && next.audioId === view.audioId &&
            next.audioName === view.audioName && next.subtitleName === view.subtitleName && next.captionRisk === view.captionRisk &&
            next.sourceCaptionHint === view.sourceCaptionHint && next.sourceAudioMode === view.sourceAudioMode &&
            JSON.stringify(next.captionChecks) === JSON.stringify(view.captionChecks) &&
            next.mutedSourceCount === view.mutedSourceCount &&
            JSON.stringify(arrayOf(next.segments)) === JSON.stringify(arrayOf(view.segments))
        return true
    }

    function ownerLossReason() {
        // Read the input that changed; its derived bindings need not have
        // caught up yet. Text focus inside this dialog is not window loss.
        if (ownerWindow?.active !== true) return "window_inactive"
        if (origin !== currentProject || origin !== studio.projectId) return "project_changed"
        if (frozenGoal !== currentGoal) return "goal_changed"
        return ownerAvailable ? "" : "owner_unavailable"
    }
    function observeOwner() {
        if (!cycleActive || leaving) return
        const reason = ownerLossReason()
        if (reason) relinquish(reason)
    }
    function present(project, goal) {
        if (cycleActive || visible || ownerWindow?.active !== true || !ownerAvailable || !project ||
                project !== currentProject || project !== studio.projectId || goal !== currentGoal || !goal.trim()) return
        const ticket = ++epoch
        leaving = false
        applied = false
        clearBatch()
        frozenGoal = goal
        revision = studio.project.revision
        route = ({})
        marks = ({})
        notesWarning = ""
        goalIssue = ""
        view = ({ phase: "opening" })
        origin = project
        if (ticket !== epoch) return
        const before = ownerLossReason()
        if (before) { relinquish(before); return }
        const lease = studio.beginSelectedPlan(project, goal)
        if (ticket !== epoch) {
            if (lease) studio.cancelSelectedPlan(lease)
            if (epoch === ticket + 1 && current && !ownerLossReason() && phase === "error" &&
                    origin === project && frozenGoal === goal) open()
            return
        }
        const after = ownerLossReason()
        if (after) {
            if (lease) studio.cancelSelectedPlan(lease)
            if (ticket === epoch) relinquish(after)
            return
        }
        cycle = lease || ""
        open()
        if (ticket !== epoch) return
        if (cycle) sync(cycle) // begin may have notified before returning its lease
        else fail("本批暂不可编排")
    }
    function detachLease() {
        const lease = cycle
        ++epoch
        cycle = ""
        operation = ""
        trackReview = ({})
        return lease
    }
    function fail(reason) {
        if (!cycleActive || leaving) return
        const lease = detachLease()
        view = ({ phase: "error", reason })
        marks = ({})
        notesWarning = ""
        goalIssue = ""
        clearBatch()
        if (lease) studio.cancelSelectedPlan(lease)
        if (opened && current) dismiss.forceActiveFocus(Qt.PopupFocusReason)
    }
    function retirePopup(reason) {
        if (leaving) return
        // Invalidate the cycle and remove its contents before close/animation
        // signals (or a synchronous native cancellation notification).
        leaving = true
        const lease = detachLease()
        view = ({})
        route = ({})
        marks = ({})
        notesWarning = ""
        goalIssue = ""
        clearBatch()
        // Fixed local codes only. Do not log a goal, identifier, note or route.
        if (reason) console.info("antcut.selected_plan.ui_revoke", reason)
        if (lease && !applied) studio.cancelSelectedPlan(lease)
    }
    function resetPopup() {
        if (!cycleActive) return
        const project = origin, goal = frozenGoal, outcome = applied
        retirePopup()
        popupShown = false
        frozenGoal = ""
        revision = null
        origin = ""
        finishedPlan(project, goal, outcome)
    }
    function relinquish(reason) {
        if (!cycleActive || leaving) return
        const closingEpoch = epoch + 1
        retirePopup(reason)
        if (closingEpoch !== epoch || !cycleActive) return
        // A cycle that entered the popup waits for its own onClosed before
        // releasing origin, even if the visual close is already in flight.
        if (!popupShown) resetPopup()
        else if (visible) reject()
    }
    function sync(lease) {
        if (reading || !visible || !current || !lease || lease !== cycle) return
        reading = true
        try {
            const next = studio.selectedPlanView(lease) || ({})
            if (!current || lease !== cycle) return
            if (next.project !== origin || next.goal !== frozenGoal) {
                fail("本次编排已失效")
            } else if (next.phase === "error") {
                fail(textValue(next.reason, 48) ? next.reason : "本次编排未完成")
            } else if (phase !== "opening" && next.phase !== "applied" &&
                    (!sameBatch(next) || (next.phase !== "choose" && !sameRoute(next)))) {
                fail("素材或连接已变化")
            } else if (next.phase === phase) {
                if (!sameView(next) || (phase === "candidate" && !syncTrackReview(next.nativeReview, false)))
                    fail("内容已变化，请重开")
                else if (phase === "notes" && operation === "notes" && textValue(next.notesIssue, 24)) {
                    notesWarning = next.notesIssue
                    operation = ""
                }
            } else if (phase === "opening" && next.phase === "choose" && setupBatch(next)) {
                view = next
            } else if (operation === "local" && next.phase === "preparing") {
                view = next
            } else if (operation === "local" && next.phase === "notes" && notesValid(next)) {
                goalIssue = studio.selectedPlanTextIssue(lease, "", -1, frozenGoal) ? "取消后改写目标" : ""
                operation = ""
                view = next
            } else if (operation === "notes" && next.phase === "disclose" && disclosureValid(next)) {
                operation = ""
                view = next
            } else if (operation === "send" && next.phase === "sending") {
                view = next
            } else if (operation === "send" && next.phase === "candidate" && candidateValid(next) &&
                    syncTrackReview(next.nativeReview, true)) {
                operation = ""
                const candidate = Object.assign({}, next)
                delete candidate.nativeReview
                view = candidate
            } else if (operation === "apply" && next.phase === "applying") {
                trackReview = ({})
                view = next
            } else if (operation === "apply" && next.phase === "applied" && next.trackProfile === boundProfile) {
                applied = true
                detachLease()
                close()
            } else {
                fail("本次编排已失效")
            }
        } finally {
            reading = false
        }
    }
    function selectRoute(item) {
        if (!opened || !current || !cycle || phase !== "choose" || operation ||
                !arrayOf(view.routes).some(candidate => candidate.key === item.key && candidate.endpoint === item.endpoint &&
                    candidate.model === item.model)) return
        route = item
    }
    function beginOperation(expected, name) {
        if (!opened || !current || ownerLossReason() || !cycle || phase !== expected || operation || reading) return false
        if (studio.project.revision !== revision) { fail("草稿已变化，请重开"); return false }
        if (!sameBatch(view) || (phase !== "choose" && !sameRoute(view))) { fail("素材或连接已变化"); return false }
        const lease = cycle
        operation = name
        dismiss.forceActiveFocus(Qt.PopupFocusReason)
        return current && !ownerLossReason() && cycle === lease && phase === expected && operation === name
    }
    function prepareLocal() {
        if (route.key && beginOperation("choose", "local")) studio.prepareSelectedPlan(cycle, route.key, [])
    }
    function observation(point) {
        if (!point) return ""
        const text = point.localObservation
        return !point.summary && textValue(text, 400) &&
            !/[\u0000-\u001f\u007f-\u009f\u200b-\u200f\u2028-\u202e\u2060-\u206f\ufeff\ufffc\ufffd]/.test(text) ? text : ""
    }
    function checkNote(source, ordinal, text) {
        if (text.length > 120) return "摘要过长" // bound paste conversion before calling native
        if (!text.trim()) return ""
        return studio.selectedPlanTextIssue(cycle, source, ordinal, text)
    }
    function toggleNote(point, index) {
        if (!opened || !current || phase !== "notes" || operation) return
        const id = pointId(point), copy = Object.assign({}, marks)
        if (Object.prototype.hasOwnProperty.call(copy, id)) delete copy[id]
        else {
            const row = notePoints[index]
            if (noteIds.length >= 16 || !row || pointId(row) !== id) return
            copy[id] = {source: row.source, ordinal: row.ordinal, summary: row.summary, index,
                issue: checkNote(row.source, row.ordinal, row.summary)}
        }
        notesWarning = ""
        marks = copy
    }
    function editNote(point, summary) {
        const id = pointId(point), prior = marks[id]
        if (!opened || !current || phase !== "notes" || operation || !prior || prior.summary === summary) return
        const copy = Object.assign({}, marks)
        copy[id] = {source: prior.source, ordinal: prior.ordinal, summary, index: prior.index,
            issue: checkNote(prior.source, prior.ordinal, summary)}
        notesWarning = ""
        marks = copy
    }
    function notesForReview() {
        if (!current || phase !== "notes" || goalIssue) return []
        const selected = noteIds.map(id => marks[id])
        if (selected.length < 2 || selected.length > 16 ||
                new Set(selected.map(note => note.source)).size !== 2 ||
                !selected.every(note => !note.issue && textValue(note.summary, 120))) return []
        // Never pass a display row (or any of its local context) to Studio.
        return selected.sort((a, b) => a.index - b.index)
            .map(note => ({source: note.source, ordinal: note.ordinal, summary: note.summary}))
    }
    function previewDisclosure() {
        const notes = notesForReview()
        if (notes.length && beginOperation("notes", "notes")) studio.prepareSelectedPlan(cycle, route.key, notes)
    }
    function sendApproved() {
        if (disclosureValid(view) && beginOperation("disclose", "send"))
            studio.sendSelectedPlan(cycle, view.reviewKey)
    }
    function changeTrackReview(role) {
        if (!opened || !current || !cycle || phase !== "candidate" || operation || reading || reviewAction ||
                (role !== "audio" && (role !== "subtitle" || !paired)) ||
                !trackReview.generation || !candidateValid(view)) return
        const lease = cycle
        const generation = trackReview.generation
        const key = view.candidateKey
        const approved = role === "audio" ? !audioReviewed : !subtitleReviewed
        reviewAction = role
        try {
            const accepted = studio.setSelectedPlanTrackReview(lease, key, generation, role, approved)
            if (current && cycle === lease && phase === "candidate" &&
                    (!accepted || generation === trackReview.generation)) fail("核对已变化，请重开")
        } finally {
            reviewAction = ""
        }
    }
    function applyApproved() {
        if (!reviewConfirmed || reviewAction || !trackReview.generation || !candidateValid(view)) return
        const lease = cycle, key = view.candidateKey, generation = trackReview.generation, audio = boundAudio
        if (!beginOperation("candidate", "apply")) return
        if (reviewConfirmed && trackReview.generation === generation && view.candidateKey === key &&
                studio.applyReviewedSelectedPlan(lease, key, audio, generation)) return
        if (current && cycle === lease && (phase === "candidate" || phase === "applying"))
            fail("核对已变化，请重开")
    }
    function observeProject() {
        if (!cycleActive || leaving) return
        const reason = ownerLossReason()
        if (reason) { relinquish(reason); return }
        if (studio.project.revision !== revision && operation !== "apply") fail("草稿已变化，请重开")
    }
    onCurrentProjectChanged: observeOwner()
    onCurrentGoalChanged: observeOwner()
    onOwnerAvailableChanged: observeOwner()
    onOwnerWindowChanged: if (cycleActive) relinquish("owner_window_changed")
    onAboutToShow: popupShown = true
    onOpened: {
        const reason = ownerLossReason()
        if (!current || reason) { relinquish(reason); return }
        dismiss.forceActiveFocus(Qt.PopupFocusReason)
        if (cycle && phase === "opening") sync(cycle)
    }
    onAboutToHide: retirePopup()
    onClosed: resetPopup()
    Component.onDestruction: {
        if (cycle && typeof studio !== "undefined" && studio && !applied) {
            leaving = true
            studio.cancelSelectedPlan(detachLease())
        }
    }
    Connections {
        target: root.ownerWindow
        function onActiveChanged() { root.observeOwner() }
    }
    Connections {
        target: studio
        enabled: root.cycleActive && !root.leaving
        function onSelectedPlanChanged() { root.sync(root.cycle) }
        function onProjectChanged() { root.observeProject() }
        function onSettingsChanged() { if (root.cycle || root.phase === "opening") root.fail("设置已变化，请重开") }
    }

    // The control only projects UI state. Mouse, keyboard and either native
    // AX activation route go through clicked; AX never writes checked.
    component PlanCheck: AntCheckBox {
        id: control
        nextCheckState: function() { return control.checked ? Qt.Checked : Qt.Unchecked }
        Accessible.onPressAction: if (control.visible && control.enabled) control.click()
        Accessible.onToggleAction: if (control.visible && control.enabled) control.click()
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 8

        AntReadOnlyText {
            objectName: "selectedPlanStatus"
            visible: !!text
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            Layout.minimumHeight: 0
            Layout.fillHeight: root.phase === "error"
            text: root.status
            color: root.phase === "error" || (root.phase === "notes" && !root.operation)
                ? Theme.warning : Theme.secondary
        }
        AntProgressBar {
            visible: !!root.operation
            Layout.fillWidth: true
            indeterminate: visible
        }
        Loader {
            visible: !!sourceComponent
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumWidth: 0
            Layout.minimumHeight: 0
            sourceComponent: root.phase === "choose" ? chooser : root.phase === "notes" ? notesPage :
                root.phase === "disclose" ? disclosurePage : root.phase === "candidate" ? candidatePage : null
        }

        Flow {
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            spacing: 8
            ActionButton {
                id: dismiss
                objectName: "selectedPlanCancel"
                text: root.operation === "send" ? "停止" : root.phase === "error" ? "关闭" : "取消"
                onClicked: root.relinquish()
            }
            ActionButton {
                objectName: "selectedPlanPrepare"
                visible: root.phase === "choose" && root.arrayOf(root.view.routes).length > 0
                enabled: root.current && root.opened && !root.operation && !!root.route.key
                primary: true
                text: "本机准备"
                onClicked: root.prepareLocal()
            }
            ActionButton {
                objectName: "selectedPlanReviewNotes"
                visible: root.phase === "notes"
                enabled: root.current && root.opened && root.canReviewNotes
                primary: true
                text: "核对发送内容"
                onClicked: root.previewDisclosure()
            }
            ActionButton {
                objectName: "selectedPlanSend"
                visible: root.phase === "disclose"
                enabled: root.current && root.opened && !root.operation && !!root.view.reviewKey
                primary: true
                text: "同意并编排"
                onClicked: root.sendApproved()
            }
            ActionButton {
                objectName: "selectedPlanApply"
                visible: root.phase === "candidate"
                enabled: visible && root.current && root.opened && !root.operation && !root.reviewAction &&
                    !!root.trackReview.generation && root.reviewConfirmed && root.candidateValid(root.view)
                primary: true
                text: "应用草稿"
                onClicked: root.applyApproved()
            }
        }
    }

    Component {
        id: chooser
        ScrollView {
            id: chooserScroll
            contentWidth: availableWidth
            clip: true
            ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
            ScrollBar.vertical.policy: ScrollBar.AsNeeded
            ColumnLayout {
                width: chooserScroll.availableWidth
                spacing: 8
                Repeater {
                    model: root.batchFiles
                    RowLayout {
                        id: fileRow
                        required property var modelData
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        spacing: 8
                        LabelText { text: root.kindLabel(fileRow.modelData.kind); color: Theme.secondary }
                        AntReadOnlyText {
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            text: fileRow.modelData.name
                        }
                    }
                }
                LabelText {
                    visible: root.wavOnly
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    wrapMode: Text.Wrap
                    text: "未选外挂字幕"
                    color: Theme.secondary
                }
                LabelText {
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    text: root.arrayOf(root.view.routes).length ? "规划模型" : "请先配置独立文本模型"
                    color: Theme.secondary
                }
                Repeater {
                    model: root.arrayOf(root.view.routes)
                    PlanCheck {
                        id: routeChoice
                        required property var modelData
                        required property int index
                        objectName: "selectedPlanRoute-" + index
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        enabled: root.current && root.opened && !root.operation
                        text: modelData.label + " · " + modelData.model
                        Accessible.name: text
                        checked: root.route.key === modelData.key
                        onClicked: root.selectRoute(routeChoice.modelData)
                    }
                }
            }
        }
    }

    Component {
        id: notesPage
        ColumnLayout {
            spacing: 8
            LabelText {
                objectName: "selectedPlanNotesCount"
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                wrapMode: Text.Wrap
                text: "每个视频至少选一条 · 已选 " + root.noteIds.length + " / 16"
                color: Theme.secondary
            }
            ListView {
                id: pointsList
                objectName: "selectedPlanPoints"
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.minimumWidth: 0
                Layout.minimumHeight: 0
                model: root.notePoints
                spacing: 8
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: ScrollBar {}
                delegate: ColumnLayout {
                    id: entry
                    required property var modelData
                    required property int index
                    readonly property string selectionKey: root.pointId(modelData)
                    readonly property bool marked: !!root.marks[selectionKey]
                    readonly property string localText: root.current && root.opened && !root.operation ?
                        root.observation(modelData) : ""
                    readonly property string note: root.marks[selectionKey]?.summary || ""
                    readonly property string issue: root.marks[selectionKey]?.issue || ""
                    width: Math.max(0, pointsList.width - 12)
                    spacing: 4
                    // In a short window a whole row may no longer fit. Keep
                    // the focused viewport in reach without taking focus.
                    function revealFocus() {
                        if (!root.current || !root.opened || root.operation || index < 0 || !pointsList.height) return
                        const target = summaryField.activeFocus ? summaryScroll :
                            localView.textView.activeFocus ? localView : pick.activeFocus ? pick : null
                        if (!target || !target.visible) return
                        if (height <= pointsList.height) {
                            pointsList.positionViewAtIndex(index, ListView.Contain)
                            return
                        }
                        const top = target.mapToItem(pointsList.contentItem, 0, 0).y
                        const bottom = top + Math.min(target.height, pointsList.height)
                        if (top < pointsList.contentY) pointsList.contentY = top
                        else if (bottom > pointsList.contentY + pointsList.height)
                            pointsList.contentY = bottom - pointsList.height
                    }
                    onHeightChanged: Qt.callLater(revealFocus)
                    Connections {
                        target: pointsList
                        function onHeightChanged() { Qt.callLater(entry.revealFocus) }
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        spacing: 8
                        PlanCheck {
                            id: pick
                            objectName: "selectedPlanPoint-" + entry.index
                            Layout.minimumWidth: Theme.controlSm
                            enabled: root.current && root.opened && !root.operation &&
                                (entry.marked || root.noteIds.length < 16)
                            checked: entry.marked
                            text: root.time(entry.modelData.sampleMs)
                            Accessible.name: entry.modelData.name + " " + text
                            onClicked: root.toggleNote(entry.modelData, entry.index)
                            onActiveFocusChanged: if (activeFocus) entry.revealFocus()
                        }
                        AntReadOnlyText {
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            text: entry.modelData.name
                        }
                    }
                    LabelText {
                        visible: !!entry.localText
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        text: "画面识别 · 仅本机核对"
                        color: Theme.secondary
                        font.pixelSize: 12
                    }
                    AntReadOnlyText {
                        id: localView
                        objectName: "selectedPlanLocalObservation-" + entry.index
                        visible: !!entry.localText
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        maximumHeight: Math.min(Theme.diagnosticMaximumHeight, Math.max(Theme.controlSm, pointsList.height / 3))
                        text: entry.localText
                        Binding {
                            target: localView.textView
                            property: "activeFocusOnTab"
                            value: localView.visible
                        }
                        Connections {
                            target: localView.textView
                            function onActiveFocusChanged() { if (localView.textView.activeFocus) entry.revealFocus() }
                        }
                    }
                    AntReadOnlyText {
                        visible: !entry.marked && !entry.localText
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        text: entry.modelData.summary || "需手填画面摘要"
                        color: Theme.secondary
                    }
                    RowLayout {
                        visible: entry.marked
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        spacing: 8
                        LabelText {
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            text: entry.issue || "待发摘要 · 请脱敏"
                            color: entry.issue ? Theme.warning : Theme.secondary
                            font.pixelSize: 12
                        }
                        LabelText {
                            text: entry.note.length + " / 120"
                            color: entry.note.length > 120 ? Theme.warning : Theme.secondary
                            font.pixelSize: 12
                        }
                    }
                    AntTextScroll {
                        id: summaryScroll
                        visible: entry.marked
                        editor: summaryField
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        minimumEditorHeight: Theme.controlSm
                        maximumEditorHeight: Math.min(Theme.captionInputMaximum, Math.max(Theme.controlSm, pointsList.height - Theme.controlSm))
                        AntTextArea {
                            id: summaryField
                            objectName: "selectedPlanNote-" + entry.index
                            enabled: root.current && root.opened && entry.marked && !root.operation
                            textFormat: TextEdit.PlainText
                            text: entry.note
                            placeholderText: "用自己的话描述画面"
                            Accessible.name: entry.modelData.name + " " + root.time(entry.modelData.sampleMs) + " 画面摘要"
                            onTextChanged: if (activeFocus && entry.marked) root.editNote(entry.modelData, text)
                            onActiveFocusChanged: if (activeFocus) entry.revealFocus()
                            Keys.onPressed: event => {
                                if (inputMethodComposing && event.key === Qt.Key_Escape) event.accepted = true
                            }
                        }
                    }
                }
            }
        }
    }

    Component {
        id: disclosurePage
        ColumnLayout {
            id: disclosure
            spacing: 8
            readonly property string inventory: inventoryFor(root.view.reviewJson || "")
            property bool raw: false
            readonly property bool showingJson: raw || !inventory
            readonly property real routeLimit: Math.min(Theme.diagnosticMaximumHeight,
                (height - scopeRow.implicitHeight - 3 * spacing - Theme.controlSm) / 2)

            // Read-only projection of Ordinary Selected Picture v2. Never derive
            // outgoing content from local observations, filenames or checkboxes.
            function shape(value, fields, optional = null) {
                if (!value || typeof value !== "object" || Array.isArray(value)) return false
                const keys = Object.keys(value)
                return keys.length === fields.length + (keys.includes(optional) ? 1 : 0) &&
                    fields.every(key => keys.includes(key))
            }
            function timestampShape(stamp) {
                if (stamp?.status === "unavailable") return shape(stamp, ["status"])
                // Only display sampleMs. Leave rational time conversion to Studio.
                return shape(stamp, ["status", "pts", "timeBaseNumerator", "timeBaseDenominator"], "epoch") &&
                    stamp.status === "exact" && root.integer(stamp.pts, 0, 9007199254740991) &&
                    root.integer(stamp.timeBaseNumerator, 1, 1000000000) &&
                    root.integer(stamp.timeBaseDenominator, 1, 1000000000) &&
                    (stamp.epoch === undefined || stamp.epoch === 0)
            }
            function quotedLiteral(value) {
                // JSON quotes escape ASCII controls and cannot be closed by the
                // input. Also escape C1, line/paragraph separators and Unicode
                // format controls (incl. bidi) so a value cannot add a row.
                const escapeUnits = match => {
                    let units = ""
                    for (let i = 0; i < match.length; ++i)
                        units += "\\u" + match.charCodeAt(i).toString(16).padStart(4, "0")
                    return units
                }
                const formatBmp = /[\u007f-\u009f\u00ad\u0600-\u0605\u061c\u06dd\u070f\u0890-\u0891\u08e2\u180e\u200b-\u200f\u2028-\u202e\u2060-\u206f\ufeff\ufff9-\ufffb]/g
                const formatSupplement = /(?:\ud804[\udcbd\udccd]|\ud80d[\udc30-\udc3f]|\ud82f[\udca0-\udca3]|\ud834[\udd73-\udd7a]|\udb40[\udc01\udc20-\udc7f])/g
                return JSON.stringify(value).replace(formatBmp, escapeUnits).replace(formatSupplement, escapeUnits)
            }
            function inventoryFor(json) {
                if (!json) return ""
                try {
                    const data = JSON.parse(json)
                    if (!shape(data, ["version", "dispatch", "writeAuthority", "goal", "videos",
                            "targetDurationMs", "unobservedTime", "localTracks"]) ||
                            data.version !== 2 || data.writeAuthority !== false || data.unobservedTime !== "unknown" ||
                            data.localTracks !== "fixed_locally_no_literals" || !root.textValue(data.goal, 600) ||
                            !root.integer(data.targetDurationMs, 500, 120000) || !Array.isArray(data.videos) ||
                            data.videos.length !== 2 || typeof data.dispatch !== "string" ||
                            !/^d[0-9a-f]{32}$/.test(data.dispatch)) return ""

                    // Studio supplies compact JSON. Ambiguous (e.g. duplicate)
                    // keys or a lossy round trip must fall back to the original.
                    if (JSON.stringify(data) !== json) return ""

                    const sections = [], timeLists = []
                    let notes = 0, points = 0
                    for (let i = 0; i < data.videos.length; ++i) {
                        const video = data.videos[i]
                        if (!shape(video, ["source", "sourceRanges", "points"]) ||
                                video.source !== data.dispatch + "_v" + i || !Array.isArray(video.sourceRanges) ||
                                !video.sourceRanges.length || video.sourceRanges.length > 128 ||
                                !Array.isArray(video.points) || !video.points.length || video.points.length > 4096) return ""
                        const spans = [], reviewed = [], times = []
                        let end = -1
                        for (const span of video.sourceRanges) {
                            if (!shape(span, ["startMs", "endMs"]) || !root.integer(span.startMs, end + 1, 600000) ||
                                    !root.integer(span.endMs, span.startMs + 1, 600000)) return ""
                            spans.push(root.time(span.startMs) + " 至 " + root.time(span.endMs))
                            end = span.endMs
                        }
                        let prev = -1, range = 0
                        for (let n = 0; n < video.points.length; ++n) {
                            const p = video.points[n]
                            if (!shape(p, ["ordinal", "sampleMs", "sourceTimestamp", "coverage"], "reviewedVisualNote") ||
                                    p.ordinal !== n || p.coverage !== "sample_point_only" ||
                                    !root.integer(p.sampleMs, prev + 1, end - 1) || !timestampShape(p.sourceTimestamp)) return ""
                            while (p.sampleMs >= video.sourceRanges[range].endMs) ++range
                            if (p.sampleMs < video.sourceRanges[range].startMs) return ""
                            prev = p.sampleMs
                            const at = "#" + p.ordinal + " · 采样点 " + root.time(p.sampleMs)
                            const exact = p.sourceTimestamp.status === "exact"
                            if (p.reviewedVisualNote === undefined) {
                                times.push(exact ? at : at + "（无精确源时间）")
                            } else {
                                if (!exact || !root.textValue(p.reviewedVisualNote, 120) || ++notes > 16) return ""
                                reviewed.push(at + "　" + quotedLiteral(p.reviewedVisualNote))
                            }
                        }
                        if (!reviewed.length) return ""
                        points += video.points.length
                        const title = "视频 " + (i + 1) + "（" + video.source.slice(data.dispatch.length + 1) + "）"
                        sections.push(title + " · 源区间 " + spans.join("、") + "\n" + reviewed.join("\n"))
                        if (times.length) timeLists.push(title + " · 仅时点 " + times.length + " 处\n" + times.join("\n"))
                    }
                    const totals = "目标时长 " + root.time(data.targetDurationMs) + " · " + notes + " 条摘要 · " +
                        (points - notes) + " 处仅时点"
                    // Keep both videos' notes ahead of potentially long timing inventories.
                    return totals + "\n目标：" + quotedLiteral(data.goal) +
                        "\n编号从 0 开始，精确源时间见原始 JSON\n\n" + sections.concat(timeLists).join("\n\n")
                } catch (ignored) {
                    return ""
                }
            }

            AntReadOnlyText {
                objectName: "selectedPlanDestination"
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                maximumHeight: Math.max(minimumHeight, disclosure.routeLimit)
                text: "发送至\n" + (root.view.endpoint || "")
            }
            AntReadOnlyText {
                objectName: "selectedPlanModel"
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                maximumHeight: Math.max(minimumHeight, disclosure.routeLimit)
                text: "模型：" + (root.view.model || "")
            }
            RowLayout {
                id: scopeRow
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                spacing: 8
                LabelText {
                    objectName: "selectedPlanDisclosureScope"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    wrapMode: Text.Wrap
                    elide: Text.ElideNone
                    text: "仅 1 次请求：目标、画面摘要和时码\n不发送音视频或字幕原文"
                    color: Theme.secondary
                }
                ActionButton {
                    objectName: "selectedPlanReviewToggle"
                    visible: !!disclosure.inventory
                    enabled: visible && root.current && root.opened && !root.operation
                    text: disclosure.raw ? "发送清单" : "原始 JSON"
                    onClicked: {
                        if (!activeFocus) forceActiveFocus(Qt.MouseFocusReason)
                        disclosure.raw = !disclosure.raw
                    }
                }
                LabelText {
                    visible: !disclosure.inventory
                    text: "仅显示原始 JSON"
                    color: Theme.warning
                }
            }
            AntReadOnlyText {
                id: outgoing
                objectName: disclosure.showingJson ? "selectedPlanOutgoingPayload" : "selectedPlanOutgoingInventory"
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.minimumWidth: 0
                Layout.minimumHeight: 0
                maximumHeight: Theme.consentDialogMaximumHeight
                text: disclosure.showingJson ? (root.view.reviewJson || "") : disclosure.inventory
                Binding { target: outgoing.textView; property: "activeFocusOnTab"; value: true }
            }
        }
    }

    Component {
        id: candidatePage
        ListView {
            id: candidateList
            model: root.arrayOf(root.view.segments)
            spacing: 8
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar {}
            header: LabelText {
                objectName: "selectedPlanCandidateStatus"
                width: Math.max(0, candidateList.width - 12)
                wrapMode: Text.Wrap
                text: "未生成成片 · 总长 " + root.time(root.arrayOf(root.view.segments).reduce((sum, row) => sum + row.durationMs, 0))
                color: Theme.secondary
            }
            delegate: ColumnLayout {
                id: segment
                required property var modelData
                required property int index
                objectName: "selectedPlanSegment-" + index
                width: Math.max(0, candidateList.width - 12)
                spacing: 4
                RowLayout {
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    spacing: 8
                    LabelText {
                        text: "#" + (segment.index + 1)
                        color: Theme.secondary
                        Layout.alignment: Qt.AlignTop
                    }
                    AntReadOnlyText {
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        text: segment.modelData.assetName
                    }
                }
                AntReadOnlyText {
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    text: "草稿 " + root.time(segment.modelData.startMs) + " · 素材 " + segment.modelData.assetNumber + " 入点 " +
                        root.time(segment.modelData.inMs) + " · 时长 " + root.time(segment.modelData.durationMs)
                    color: Theme.secondary
                }
            }
            footer: ColumnLayout {
                id: candidateFooter
                width: Math.max(0, candidateList.width - 12)
                spacing: 8
                function revealFocus() {
                    if (!root.current || !root.opened || root.operation || !candidateList.height) return
                    const target = audioCheck.activeFocus ? audioCheck : subtitleCheck.activeFocus ? subtitleCheck :
                        captionCheckLines.textView.activeFocus ? captionCheckLines : null
                    if (!target || !target.visible) return
                    if (height <= candidateList.height) { candidateList.positionViewAtEnd(); return }
                    const top = target.mapToItem(candidateList.contentItem, 0, 0).y
                    const bottom = top + Math.min(target.height, candidateList.height)
                    if (top < candidateList.contentY) candidateList.contentY = top
                    else if (bottom > candidateList.contentY + candidateList.height)
                        candidateList.contentY = bottom - candidateList.height
                }
                onHeightChanged: Qt.callLater(revealFocus)
                Connections {
                    target: candidateList
                    function onHeightChanged() { Qt.callLater(candidateFooter.revealFocus) }
                }
                AntReadOnlyText {
                    objectName: "selectedPlanCandidateAudio"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    text: "外配：" + (root.view.audioName || "")
                }
                LabelText {
                    id: audioEffect
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    wrapMode: Text.Wrap
                    text: {
                        if (root.phase !== "candidate") return ""
                        if (root.view.sourceAudioMode === "selected_wav_no_extra_track") return "未检测到视频原声轨"
                        if (root.view.mutedSourceCount === 2) return "两个视频原声归零，可恢复"
                        const source = root.arrayOf(root.view.segments).find(row => row.sourceMuted)
                        return source ? "素材 " + source.assetNumber + " 原声归零，可恢复" : ""
                    }
                    color: Theme.secondary
                }
                PlanCheck {
                    id: audioCheck
                    objectName: "selectedPlanConfirmAudio"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    text: "仅用外配 WAV"
                    Accessible.name: text + "，" + audioEffect.text
                    enabled: root.current && root.opened && !root.operation
                    checked: root.audioReviewed
                    onActiveFocusChanged: if (activeFocus) candidateFooter.revealFocus()
                    onClicked: root.changeTrackReview("audio")
                }
                AntReadOnlyText {
                    objectName: "selectedPlanCandidateSubtitle"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    text: root.wavOnly ? "未选外挂字幕" : "字幕：" + (root.view.subtitleName || "")
                }
                LabelText {
                    objectName: "selectedPlanCaptionRisk"
                    visible: root.paired
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    wrapMode: Text.Wrap
                    text: root.view.captionRisk || ""
                    color: Theme.warning
                }
                LabelText {
                    objectName: "selectedPlanSourceCaptionHint"
                    visible: !!text
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    wrapMode: Text.Wrap
                    text: root.view.sourceCaptionHint || ""
                    color: Theme.warning
                }
                AntReadOnlyText {
                    id: captionCheckLines
                    objectName: "selectedPlanCaptionChecks"
                    visible: !!text
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    text: root.captionCheckText()
                    color: Theme.secondary
                    Binding { target: captionCheckLines.textView; property: "activeFocusOnTab"; value: captionCheckLines.visible }
                    Connections {
                        target: captionCheckLines.textView
                        function onActiveFocusChanged() {
                            if (captionCheckLines.textView.activeFocus) candidateFooter.revealFocus()
                        }
                    }
                }
                PlanCheck {
                    id: subtitleCheck
                    objectName: "selectedPlanConfirmSubtitle"
                    visible: root.paired
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    text: "字幕停用，保留可编辑"
                    enabled: root.paired && root.current && root.opened && !root.operation
                    checked: root.subtitleReviewed
                    onActiveFocusChanged: if (activeFocus) candidateFooter.revealFocus()
                    onClicked: root.changeTrackReview("subtitle")
                }
            }
        }
    }
}
