import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// Presentation for one entry with one native cycle. No experimental,
// assistant, bin selection or all-source authority is shared here.
AntDialog {
    id: root
    objectName: "selectedRecognitionEntry"
    anchors.centerIn: Overlay.overlay
    modal: true
    closePolicy: Popup.CloseOnEscape
    title: showingQueue ? "本批识别" : showingDisclosure ? "确认本批" : reviewing ? "核对本批" : "素材识别"
    width: Math.max(0, Math.min(Theme.consentDialogMaximumWidth, Overlay.overlay.width - 32))
    height: Math.max(0, Math.min(Theme.consentDialogMaximumHeight, Overlay.overlay.height - 32))
    standardButtons: Dialog.NoButton

    required property bool ownerAvailable
    required property bool materialAvailable
    required property bool pickerAvailable
    required property var queueView
    signal finishedEntry(string project, bool settings)
    property string origin: ""
    property string queueKey: ""
    property var sheet: ({})
    property var picked: []
    property bool leaving: false
    property bool settingsAfterClose: false
    property var documentRevision: null
    property int catalogRevision: -1
    property int epoch: 0
    property string consentCycle: ""
    property string phase: ""
    property var disclosure: ({})
    property bool confirmIssued: false

    readonly property bool cycleActive: origin.length > 0
    readonly property bool showingQueue: queueKey.length > 0
    readonly property bool current: cycleActive && ownerAvailable && (showingQueue || materialAvailable) &&
        studio.projectId === origin && !leaving
    readonly property bool queueCurrent: showingQueue && matchingQueue(queueView)
    readonly property bool reviewing: !showingQueue && sheet.state === "review"
    readonly property bool choosing: !showingQueue && sheet.state === "pick"
    readonly property bool showingDisclosure: phase === "ready" || (phase === "confirming" && !!disclosure.key)
    readonly property bool paused: showingQueue ? queueCurrent && queueView.paused === true :
        reviewing && sheet.paused === true
    readonly property bool preparing: phase === "preparing" || phase === "confirming"
    readonly property bool canPrepare: reviewing && !paused && !phase &&
        sheet.capability === "prepare" && sheet.videoCount > 0
    readonly property var queueRows: queueCurrent ? rowsForQueue(queueView) : []
    readonly property string problem: ({
        empty: "请先导入素材", limit: "已导入素材超过 64 项",
        busy: "请先结束当前任务", stale: sheet.reason || "范围变化，请重选",
        unavailable: "暂时无法读取素材列表"
    })[sheet.state] || ""
    readonly property string status: showingQueue ? (!queueCurrent ? "本批状态不可用" :
        ({ pending: "本批排队中", queued: "本批排队中", running: "本批识别中",
           completed: "本批处理结束", cancelled: "本批已停止", canceled: "本批已停止",
           failed: "本批未完成", paused: "本批已暂停" })[queueView.queueStatus] || "本批状态待核对") :
        phase === "preparing" ? "正在核对素材" : phase === "confirming" ? "正在确认权限" :
        paused ? "项目队列已暂停" :
        reviewing && !phase && !canPrepare ? sheet.reason || "当前批次暂不可识别" : ""

    function listOf(value) {
        return value && typeof value === "object" && typeof value.length === "number" ? Array.from(value) : []
    }
    function uniqueIds(ids) {
        return ids.length > 0 && new Set(ids).size === ids.length &&
            ids.every(id => typeof id === "string" && id.length > 0)
    }
    function sameIds(a, b) {
        return a.length === b.length && uniqueIds(a) && uniqueIds(b) && a.every(id => b.includes(id))
    }
    function wholeNumber(value, low, high) {
        return typeof value === "number" && value >= low && value <= high && Math.floor(value) === value
    }
    function matchingReview(value, ids, basis) {
        if (!value || value.state !== "review" || !basis || value.basis !== basis ||
                typeof value.paused !== "boolean" || !["prepare", "configure", "blocked"].includes(value.capability)) return false
        const rows = listOf(value.rows)
        if (!rows.every(row => row && typeof row === "object") ||
                !sameIds(rows.map(row => row.assetId), ids) || !wholeNumber(value.total, rows.length, 64) ||
                value.excluded !== value.total - rows.length) return false
        const count = kind => rows.filter(row => row.kind === kind).length
        return value.videoCount === count("video") && value.audioCount === count("audio") &&
            value.subtitleCount === count("subtitle") &&
            value.videoCount + value.audioCount + value.subtitleCount === rows.length &&
            rows.every(row => !row.reason && typeof row.name === "string" && row.name.length > 0)
    }
    function readyDisclosure(value) {
        if (!value || value.state !== "ready" || value.projectId !== origin ||
                sheet.capability !== "prepare" || sheet.paused !== false ||
                !matchingReview(sheet, picked, sheet.basis) || !sameIds(listOf(value.selectedIds), picked) ||
                value.videoCount !== sheet.videoCount || value.audioCount !== sheet.audioCount ||
                value.subtitleCount !== sheet.subtitleCount || value.videoCount < 1 ||
                !wholeNumber(value.frameCap, 1, 1280) || !wholeNumber(value.postCap, 1, 1024)) return {}
        const host = value.providerHost, model = value.model
        // The native view supplies the exact final URL, not a connection label.
        // Reject incomplete, ambiguous or credential-bearing projections.
        if (typeof host !== "string" ||
                !/^https?:\/\/[^\s/?#@]+\/(?:v1\/)?chat\/completions$/.test(host) ||
                typeof model !== "string" || !model.trim() || model.length > 128 ||
                /[\u0000-\u001f\u007f-\u009f\u202a-\u202e\u2066-\u2069]/.test(model)) return {}
        return { host, model, frames: value.frameCap, posts: value.postCap,
            key: JSON.stringify([origin, sheet.basis, picked, host, model, value.videoCount,
                                 value.audioCount, value.subtitleCount, value.frameCap, value.postCap]) }
    }
    function matchingQueue(view) {
        return !!view && view.projectId === origin && view.entryQueue === true &&
            view.selectedQueue === true && view.queueId === queueKey
    }
    function rowsForQueue(view) {
        const ids = listOf(view.selectedIds)
        if (!uniqueIds(ids)) return []
        const rows = listOf(view.rows).filter(row => row && ids.includes(row.assetId))
        return sameIds(rows.map(row => row.assetId), ids) ? rows : []
    }
    function rowState(state) {
        return ({ waiting: "待处理", running: "识别中", processed: "已处理", partial: "部分处理",
                  retry: "需重新授权", unsupported: "暂不支持", stale: "范围已变化" })[state] || "待核对"
    }
    function captureDocument() {
        documentRevision = studio.project.revision
        catalogRevision = studio.assetCatalogRevision
    }
    function sameDocument() {
        return current && studio.projectId === origin && documentRevision === studio.project.revision &&
            catalogRevision === studio.assetCatalogRevision
    }

    function present(project, key) {
        if (!ownerAvailable || visible || cycleActive || !project || project !== studio.projectId ||
                (!key && !pickerAvailable)) return false
        ++epoch
        leaving = false
        settingsAfterClose = false
        picked = []
        queueKey = key || ""
        origin = project
        if (showingQueue && !queueCurrent) {
            origin = ""
            queueKey = ""
            return false
        }
        captureDocument()
        sheet = showingQueue ? ({}) : studio.selectedRecognitionEntry(origin, "pick", [], "")
        open()
        return true
    }
    function detachConsent() {
        // Clear local ownership before native calls that may synchronously notify.
        const held = { cycle: consentCycle, confirmed: confirmIssued }
        ++epoch
        consentCycle = ""
        confirmIssued = false
        phase = ""
        disclosure = ({})
        return held
    }
    function discard(held) {
        if (!held.cycle) return false
        const accepted = held.confirmed && (studio.entryConsent(held.cycle) || {}).state === "started"
        if (!accepted) studio.discardEntryConsent(held.cycle)
        return accepted
    }
    function invalidate(reason) {
        if (!cycleActive || leaving || showingQueue) return
        const held = detachConsent()
        picked = []
        sheet = ({ state: "stale", reason })
        if (discard(held) && !leaving) close()
        else if (opened && current) cancel.forceActiveFocus(Qt.PopupFocusReason)
    }
    function checkDocument() {
        if (!cycleActive || leaving) return
        if (!current || studio.projectId !== origin) { reject(); return }
        if (!showingQueue && !sameDocument() && sheet.state !== "stale") invalidate("范围变化，请重选")
    }
    function modify() {
        if (!current || !opened || showingQueue || phase === "confirming") return
        const oldBasis = reviewing ? sheet.basis : ""
        const held = detachConsent()
        if (discard(held)) { if (!leaving) close(); return }
        if (!current || !opened) return
        const next = studio.selectedRecognitionEntry(origin, "pick", [], "")
        if (!oldBasis || next.basis !== oldBasis || !sameDocument()) picked = []
        captureDocument()
        sheet = next
        list.positionViewAtBeginning()
        cancel.forceActiveFocus(Qt.PopupFocusReason)
    }
    function togglePick(id, index) {
        if (!opened || !current || !choosing || !sameDocument()) return
        const row = listOf(sheet.rows)[index]
        if (!row || !id || row.assetId !== id || row.reason) return
        picked = picked.includes(id) ? picked.filter(value => value !== id) : picked.concat(id)
    }
    function review() {
        if (!opened || !current || !choosing || !picked.length) return
        if (!sameDocument()) { invalidate("范围变化，请重选"); return }
        const basis = sheet.basis
        const next = studio.selectedRecognitionEntry(origin, "review", picked.slice(), basis)
        if (!matchingReview(next, picked, basis)) {
            invalidate(next?.state === "busy" ? "请先结束当前任务" : "范围变化，请重选")
            return
        }
        sheet = next
        list.positionViewAtBeginning()
        cancel.forceActiveFocus(Qt.PopupFocusReason)
    }
    function recheckReview() {
        if (!current || !opened || !reviewing || !sameDocument()) return false
        const basis = sheet.basis
        const next = studio.selectedRecognitionEntry(origin, "review", picked.slice(), basis)
        if (!matchingReview(next, picked, basis)) return false
        sheet = next
        return true
    }
    function prepare() {
        if (!canPrepare || !pickerAvailable || !opened || !current) return
        if (!recheckReview()) { invalidate("范围变化，请重选"); return }
        if (!canPrepare) return
        const ticket = ++epoch
        phase = "preparing"
        cancel.forceActiveFocus(Qt.PopupFocusReason)
        const cycle = studio.prepareEntryConsent(origin, picked.slice(), sheet.basis)
        if (ticket !== epoch || !current || !opened || !sameDocument()) {
            if (cycle) studio.discardEntryConsent(cycle)
            return
        }
        if (!cycle) { invalidate("格式不支持或范围有变"); return }
        consentCycle = cycle
        // Native prepare is allowed to notify before returning the cycle.
        refreshConsent(cycle)
    }
    function refreshConsent(cycle) {
        if (!cycle || cycle !== consentCycle || !current) return
        const value = studio.entryConsent(cycle) || ({})
        if (value.state === "started" && confirmIssued) {
            // A real job now owns the grant. Closing the presentation is not Stop.
            detachConsent()
            close()
        } else if (!sameDocument()) {
            invalidate("范围变化，请重选")
        } else if (value.state === "preparing" && !confirmIssued && phase === "preparing") {
            return
        } else if (value.state === "confirming" && confirmIssued && phase === "confirming") {
            return
        } else if (value.state === "ready" && !confirmIssued) {
            const next = readyDisclosure(value)
            if (!next.key || (disclosure.key && next.key !== disclosure.key)) {
                invalidate("授权范围已变化")
                return
            }
            const first = phase !== "ready"
            disclosure = next
            phase = "ready"
            if (first) list.positionViewAtBeginning()
        } else {
            invalidate("格式不支持或范围有变")
        }
    }
    function consentChanged() {
        if (consentCycle && current) Qt.callLater(refreshConsent, consentCycle)
    }
    function confirm() {
        if (!current || !opened || !sameDocument() || phase !== "ready" || !consentCycle ||
                !disclosure.key || confirmIssued) return
        const cycle = consentCycle
        const latest = readyDisclosure(studio.entryConsent(cycle))
        if (!latest.key || latest.key !== disclosure.key) { invalidate("授权范围已变化"); return }
        confirmIssued = true
        phase = "confirming"
        cancel.forceActiveFocus(Qt.PopupFocusReason)
        studio.confirmEntryConsent(cycle)
        refreshConsent(cycle)
    }
    function openSettings() {
        if (!reviewing || phase || sheet.capability !== "configure" || paused) return
        if (!recheckReview()) { invalidate("范围变化，请重选"); return }
        if (sheet.capability !== "configure" || paused) return
        settingsAfterClose = true
        close()
    }
    function stopQueue(clickedUtcMs) {
        if (!opened || !current || !queueCurrent || queueView.active !== true || queueView.canStop !== true) return
        const job = queueView.jobId
        if (typeof job !== "string" || !job) return
        // This is the visible batch identity, not permission to stop a different batch.
        studio.stopEntryRecognition(origin, queueKey, job, clickedUtcMs)
        if (current && opened) cancel.forceActiveFocus(Qt.PopupFocusReason)
    }
    function resumeProjectQueue() {
        if (!opened || !current || !paused || consentCycle || phase) return
        const next = studio.sourceRecognitionView()
        if (next.projectId !== origin || next.paused !== true || next.active === true ||
                (showingQueue && !matchingQueue(next))) return
        if (!showingQueue) {
            // Reopening the pick sheet is not retry/resume of an old grant.
            picked = []
            sheet = ({ state: "stale", reason: "请重新选择素材" })
        }
        if (current && studio.projectId === origin) studio.resumeQueue()
        if (current && opened) cancel.forceActiveFocus(Qt.PopupFocusReason)
    }

    onOwnerAvailableChanged: if (cycleActive && !leaving && !ownerAvailable) reject()
    onMaterialAvailableChanged: if (cycleActive && !leaving && !showingQueue && !materialAvailable) reject()
    onOpened: {
        if (!current) { reject(); return }
        list.positionViewAtBeginning()
        cancel.forceActiveFocus(Qt.PopupFocusReason)
    }
    onAboutToHide: {
        leaving = true
        const held = detachConsent()
        picked = []
        sheet = ({})
        discard(held)
    }
    onClosed: {
        const project = origin
        const settings = settingsAfterClose && ownerAvailable && studio.projectId === project
        settingsAfterClose = false
        origin = ""
        queueKey = ""
        finishedEntry(project, settings)
    }
    Component.onDestruction: if (consentCycle && typeof studio !== "undefined" && studio)
        discard(detachConsent())

    Connections {
        target: studio
        enabled: root.cycleActive && !root.leaving
        function onProjectChanged() { root.checkDocument() }
        function onAssetCatalogChanged() { root.checkDocument() }
        function onSettingsChanged() { if (root.reviewing) root.invalidate("设置变化，请重选") }
        function onSourceRecognitionChanged() { root.consentChanged() }
        function onJobsChanged() { root.consentChanged() }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 8
        LabelText {
            objectName: "selectedRecognitionScope"
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            text: root.showingQueue ? (root.queueCurrent ? "仅本批 " + root.listOf(root.queueView.selectedIds).length + " 项" : "") :
                root.reviewing ? "仅本批 " + root.picked.length + " 项 · 排除 " + root.sheet.excluded + " 项" :
                root.choosing ? "已选 " + root.picked.length + " / " + root.sheet.total : root.problem
            visible: !!text
            color: root.problem ? Theme.warning : Theme.secondary
        }
        LabelText {
            objectName: "selectedRecognitionStatus"
            visible: !!text
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            wrapMode: Text.Wrap
            text: root.status
            color: root.paused ? Theme.warning : Theme.secondary
        }
        LabelText {
            visible: root.showingQueue && root.queueCurrent && root.paused
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            wrapMode: Text.Wrap
            text: "项目队列已暂停"
            color: Theme.warning
        }
        LabelText {
            visible: root.reviewing && root.sheet.audioCount > 0 && !root.showingDisclosure
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            wrapMode: Text.Wrap
            text: "WAV 需 16 kHz 单声道 PCM16"
            color: Theme.secondary
        }
        LabelText {
            visible: root.queueCurrent && !root.queueRows.length
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            wrapMode: Text.Wrap
            text: "本批清单已变化"
            color: Theme.warning
        }
        AntProgressBar {
            visible: root.preparing || (root.queueCurrent && root.queueView.active === true)
            Layout.fillWidth: true
            indeterminate: visible
        }
        ListView {
            id: list
            objectName: "selectedRecognitionRows"
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumWidth: 0
            Layout.minimumHeight: 0
            clip: true
            spacing: 4
            boundsBehavior: Flickable.StopAtBounds
            model: root.showingQueue ? root.queueRows : root.sheet.rows || []
            ScrollBar.vertical: ScrollBar {}
            header: ColumnLayout {
                visible: root.showingDisclosure
                width: Math.max(0, list.width - 12)
                height: visible ? implicitHeight : 0
                spacing: 4
                AntReadOnlyText {
                    objectName: "selectedRecognitionDestination"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    text: "发送抽帧至\n" + (root.disclosure.host || "")
                }
                AntReadOnlyText {
                    objectName: "selectedRecognitionModel"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    text: "模型：" + (root.disclosure.model || "")
                }
                LabelText {
                    objectName: "selectedRecognitionBudget"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    wrapMode: Text.Wrap
                    text: "最多 " + (root.disclosure.frames || 0) + " 帧 / " + (root.disclosure.posts || 0) + " 次请求"
                }
                LabelText {
                    objectName: "selectedRecognitionKinds"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    wrapMode: Text.Wrap
                    text: (root.sheet.videoCount || 0) + " 视频 · " + (root.sheet.audioCount || 0) +
                        " WAV · " + (root.sheet.subtitleCount || 0) + " SRT"
                }
                LabelText {
                    objectName: "selectedRecognitionDisclosure"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    wrapMode: Text.Wrap
                    text: "抽帧可能含画面文字\n重做识别可能再次请求\n音频、字幕文件不外发\n不修改时间线"
                    color: Theme.secondary
                }
            }
            delegate: RowLayout {
                id: entryRow
                required property int index
                required property var modelData
                width: Math.max(0, list.width - 12)
                spacing: 8
                readonly property string label: (modelData.ordinal ? modelData.ordinal + ". " : "") +
                    (modelData.name || "未命名")
                readonly property string kind: modelData.kind === "video" ? "视频" :
                    modelData.kind === "audio" ? "WAV" : modelData.kind === "subtitle" ? "SRT" : ""
                AntCheckBox {
                    id: pickBox
                    objectName: "selectedRecognitionPick-" + entryRow.modelData.assetId
                    visible: root.choosing
                    enabled: root.current && root.opened && root.choosing && !entryRow.modelData.reason
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    text: entryRow.label
                    Accessible.name: entryRow.label + " " + (entryRow.modelData.reason || entryRow.kind)
                    checked: root.picked.includes(entryRow.modelData.assetId)
                    // A click changes picked, never the check state independently.
                    nextCheckState: function() { return pickBox.checked ? Qt.Checked : Qt.Unchecked }
                    onClicked: if (pickBox.enabled && pickBox.visible)
                        root.togglePick(entryRow.modelData.assetId, entryRow.index)
                    // Cocoa AXPress on a checkbox is Toggle. Override both Qt
                    // actions so neither fallback can directly write checked.
                    Accessible.onToggleAction: if (pickBox.visible) pickBox.click()
                    Accessible.onPressAction: if (pickBox.visible) pickBox.click()
                    onActiveFocusChanged: if (activeFocus) list.positionViewAtIndex(entryRow.index, ListView.Contain)
                }
                AntReadOnlyText {
                    objectName: "selectedRecognitionName-" + entryRow.modelData.assetId
                    visible: root.reviewing || root.showingQueue
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    text: entryRow.label
                }
                LabelText {
                    objectName: "selectedRecognitionKind-" + entryRow.modelData.assetId
                    Layout.minimumWidth: 0
                    Layout.maximumWidth: Math.max(0, entryRow.width / 2)
                    wrapMode: Text.WrapAnywhere
                    elide: Text.ElideNone
                    text: root.showingQueue ? root.rowState(entryRow.modelData.state) :
                        entryRow.modelData.reason || (root.reviewing && !root.showingDisclosure &&
                        entryRow.modelData.kind !== "video" ? entryRow.kind + " · 待核验" : entryRow.kind)
                    color: entryRow.modelData.reason ? Theme.warning : Theme.secondary
                    font.pixelSize: 12
                }
            }
        }
        Flow {
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            spacing: 8
            ActionButton {
                objectName: "selectedRecognitionModify"
                visible: !root.showingQueue && (root.reviewing || root.sheet.state === "stale" || root.sheet.state === "unavailable")
                enabled: root.current && root.opened && root.phase !== "confirming"
                text: root.reviewing ? "修改选择" : "重新选择"
                onClicked: root.modify()
            }
            ActionButton {
                id: cancel
                objectName: "selectedRecognitionCancel"
                text: root.showingQueue ? "关闭" : "取消"
                onClicked: root.reject()
            }
            ActionButton {
                objectName: "selectedRecognitionReview"
                visible: root.choosing
                enabled: root.opened && root.current && root.picked.length > 0
                primary: true
                text: "核对本批"
                onClicked: root.review()
            }
            ActionButton {
                objectName: "selectedRecognitionSettings"
                visible: root.reviewing && !root.phase && !root.paused && root.sheet.capability === "configure"
                enabled: root.opened && root.current
                text: "模型设置"
                onClicked: root.openSettings()
            }
            ActionButton {
                objectName: "selectedRecognitionPrepare"
                visible: root.canPrepare
                enabled: root.opened && root.current && root.pickerAvailable
                primary: true
                text: "核对授权"
                onClicked: root.prepare()
            }
            ActionButton {
                objectName: "selectedRecognitionConfirm"
                visible: root.phase === "ready" || root.phase === "confirming"
                enabled: root.current && root.opened && root.phase === "ready" && !!root.disclosure.key
                primary: true
                text: "仅识别本批"
                onClicked: root.confirm()
            }
            ActionButton {
                objectName: "selectedRecognitionResumeQueue"
                visible: root.paused && (!root.showingQueue || root.queueView.active !== true)
                enabled: root.current && root.opened && !root.phase
                text: "继续项目队列"
                onClicked: root.resumeProjectQueue()
            }
            ActionButton {
                objectName: "selectedRecognitionStop"
                visible: root.queueCurrent && root.queueView.active === true
                enabled: root.current && root.opened && root.queueView.canStop === true
                text: "停止本批"
                onClicked: root.stopQueue(Date.now())
            }
        }
    }
}
