import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// Controlled local text-only proposal. The generation and selection tokens
// are transient UI correlation, not direct native write/egress authority.
AntDialog {
    id: root
    objectName: "readOnlyIntentProposalDialog"
    title: "规划素材"
    anchors.centerIn: Overlay.overlay
    modal: true
    closePolicy: Popup.CloseOnEscape
    standardButtons: Dialog.NoButton
    width: Math.max(0, Math.min(Theme.consentDialogMaximumWidth, Overlay.overlay.width - 32))
    height: Math.max(0, Math.min(Theme.consentDialogMaximumHeight, Overlay.overlay.height - 32))
    required property string currentScope
    required property string currentGoal
    required property bool scopeReady
    property bool normalOverlayAvailable: true
    property string originalScope: ""
    property string originalGoal: ""
    property var disclosure: ({})
    property var tokens: []
    property string proposalState: ""
    property real generation: 0
    property bool committing: false
    property bool cycleActive: false
    property string reviewJob: ""
    property var review: ({})
    property var createReview: ({})
    property bool createApproved: false
    property bool transferringNormalRole: false
    signal recognitionAfterReviewClosed(string scope, string cycle)
    signal submitted(string scope, string goal)
    signal dismissed(string scope)
    signal settled()

    function openFor(scope, goal, prepared = null) {
        if (prepared?.normal === true && !normalOverlayAvailable) {
            const preparedGeneration = Number(prepared.generation || 0)
            if (preparedGeneration > 0) studio.discardReadOnlyIntentProposalUi(preparedGeneration)
            return
        }
        if (cycleActive || visible || !scopeReady || currentScope !== scope || (prepared && prepared.normal === true ? currentGoal.trim() : currentGoal) !== goal || !goal.trim()) return
        originalScope = scope
        originalGoal = goal
        disclosure = prepared || studio.prepareReadOnlyIntentProposalUi(goal)
        generation = Number(disclosure.generation || 0)
        proposalState = disclosure.state || "unavailable"
        tokens = disclosure.normal === true ? disclosure.rows.map(row => row.token) : []
        cycleActive = true
        open()
    }
    function openReview(scope, job) {
        if (cycleActive || visible || !scopeReady || !normalOverlayAvailable || currentScope !== scope) return false
        const value = studio.normalDraftIntentReview(job)
        if (!value.requiresExplicitConfirmation) return false
        originalScope = scope
        reviewJob = job
        review = value
        createReview = studio.normalRoleUiEnabled === true ? studio.prepareNormalRoleCreateUi(job) : ({})
        createApproved = false
        proposalState = "review_required"
        cycleActive = true
        open()
        return true
    }
    function checkCurrent() {
        if (!visible || committing || createApproved) return
        if (proposalState === "review_required") {
            if (!scopeReady || !normalOverlayAvailable || currentScope !== originalScope || !studio.normalDraftIntentReview(reviewJob).requiresExplicitConfirmation) {
                proposalState = "stale"
                if (createReview.cycle) studio.discardNormalRoleUi(createReview.cycle)
                createReview = ({})
            } else if (createReview.cycle && !studio.normalRoleCreateUiCurrent(createReview.cycle)) {
                // Expired/unavailable Create does not consume an otherwise
                // valid original read-only review, or mint a replacement.
                studio.retireNormalRoleCreateUi(createReview.cycle)
                createReview = ({})
            }
            return
        }
        if (proposalState !== "consent_required") return
        if (!scopeReady || currentScope !== originalScope || (disclosure.normal === true ? currentGoal.trim() : currentGoal) !== originalGoal ||
            !studio.readOnlyIntentProposalUiCurrent(originalGoal, generation)) {
            proposalState = "stale"
            studio.discardReadOnlyIntentProposalUi(generation)
        }
    }
    function reviewRows() {
        const c = review.candidate || ({}), labels = review.sourceLabels || ({})
        const purposes = {"coherent_sequence":"连贯画面","short_highlights":"精彩片段","tell_story":"叙事",
            "visual_contrast":"场景对比","owner_review":"按目标编排"}
        const pacing = {"calm":"平静","neutral":"自然","energetic":"明快","delegated":"自动"}
        const priority = {"movement":"动作","wide":"全景","detail":"细节","people":"人物","scene_contrast":"场景变化","coherence":"连贯","delegated":"自动"}
        const r = [purposes[c.goal?.purpose] || "待核对", "节奏：" + (pacing[c.goal?.pace] || "待核对"),
            "重点：" + (priority[c.goal?.visualPriority] || "待核对")]
        const d = c.duration || ({})
        r.push("时长：" + (d.mode === "fixed" ? d.minMs + "ms" : d.mode === "range" ? d.minMs + "–" + d.maxMs + "ms" :
            d.mode === "voice_end" ? "旁白长度" : "待定"))
        r.push("画面：" + (c.picture?.sources || []).map(id => labels[id]).join("、"))
        for (const pair of [["旁白",c.voice],["配乐",c.music],["字幕",c.captions]]) {
            const role = pair[1] || ({})
            r.push(pair[0] + "：" + (role.state === "use" ? (labels[role.source] || "待核对") +
                (role.gainBp !== undefined ? " · 全长/零点 · " + (role.gainBp/100) + "%" : " · 原时码") : "不使用"))
        }
        r.push("保留原声、画布；不生成、不导出")
        return r
    }
    function choose(token, checked) {
        if (checked && !tokens.includes(token) && tokens.length < 8) tokens = tokens.concat([token])
        else if (!checked) tokens = tokens.filter(v => v !== token)
    }
    function createDraft() {
        checkCurrent()
        if (!opened || !cycleActive || committing || createApproved || proposalState !== "review_required" || !createReview.cycle) return
        committing = true
        const approved = studio.approveNormalRoleCreateUi(createReview.cycle)
        committing = false
        if (!approved) {
            createReview = ({})
            checkCurrent()
            return
        }
        createApproved = true
        close()
    }
    function confirm() {
        if (createApproved) return
        checkCurrent()
        if (proposalState === "review_required") {
            committing = true
            if (studio.confirmNormalDraftIntentReview(reviewJob, review.confirmation, review.candidateHash)) {
                reviewJob = ""
                close()
            } else proposalState = "stale"
            committing = false
            return
        }
        if (proposalState !== "consent_required" || !tokens.length || committing) return
        committing = true
        const result = studio.confirmReadOnlyIntentProposalUi(originalGoal, generation, tokens)
        proposalState = result.state || "stale"
        if (proposalState === "submitted") {
            submitted(originalScope, originalGoal)
            close()
        }
        committing = false
    }
    onOpened: dismissButton.forceActiveFocus(Qt.PopupFocusReason)
    function ownerChanged() {
        if (createReview.cycle && (!scopeReady || currentScope !== originalScope)) {
            const cycle = createReview.cycle
            createReview = ({})
            createApproved = false
            studio.discardNormalRoleUi(cycle)
            if (cycleActive) close()
        } else checkCurrent()
    }
    onCurrentScopeChanged: ownerChanged()
    onCurrentGoalChanged: checkCurrent()
    onScopeReadyChanged: ownerChanged()
    onNormalOverlayAvailableChanged: {
        if (!normalOverlayAvailable && cycleActive && (reviewJob || disclosure.normal === true)) {
            if (createReview.cycle) studio.discardNormalRoleUi(createReview.cycle)
            else if (reviewJob) studio.discardNormalDraftIntentReview(reviewJob)
            else studio.discardReadOnlyIntentProposalUi(generation)
            createReview = ({})
            createApproved = false
            close()
        }
    }
    onAboutToHide: {
        // Revoke a dismissed grant immediately, not after an exit animation.
        if (createReview.cycle && !createApproved) studio.discardNormalRoleUi(createReview.cycle)
    }
    onClosed: {
        const scope = originalScope
        const approvedCycle = createApproved ? (createReview.cycle || "") : ""
        // Keep lower shortcuts blocked across the synchronous closed →
        // presentation transfer; Editor still sees the first popup closed.
        transferringNormalRole = !!approvedCycle
        if (!approvedCycle) {
            if (createReview.cycle) studio.discardNormalRoleUi(createReview.cycle)
            if (reviewJob) studio.discardNormalDraftIntentReview(reviewJob)
            else studio.discardReadOnlyIntentProposalUi(generation)
        }
        createReview = ({})
        createApproved = false
        reviewJob = ""
        review = ({})
        originalScope = ""
        originalGoal = ""
        tokens = []
        disclosure = ({})
        proposalState = ""
        generation = 0
        cycleActive = false
        // Only actual Popup.closed may change the old approval phase.
        // The second popup must then emit its own actual Popup.opened.
        if (approvedCycle) {
            if (scopeReady && normalOverlayAvailable && currentScope === scope) {
                const next = studio.normalRoleReviewPopupClosed(approvedCycle)
                if (next) {
                    recognitionAfterReviewClosed(scope, next)
                    transferringNormalRole = false
                    return
                }
            }
            studio.discardNormalRoleUi(approvedCycle)
        }
        transferringNormalRole = false
        dismissed(scope)
        settled()
    }
    Component.onDestruction: if (typeof studio !== "undefined" && studio) {
        if (createReview.cycle) studio.discardNormalRoleUi(createReview.cycle)
        if (reviewJob) studio.discardNormalDraftIntentReview(reviewJob)
        else if (generation > 0) studio.discardReadOnlyIntentProposalUi(generation)
    }
    Timer {
        running: root.visible && (root.proposalState === "consent_required" || root.proposalState === "review_required")
        interval: 800
        repeat: true
        onTriggered: root.checkCurrent()
    }
    ColumnLayout {
        anchors.fill: parent
        spacing: 8
        Flickable {
            id: scopeScroll
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumHeight: 0
            contentWidth: width
            contentHeight: details.implicitHeight
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
            ColumnLayout {
                id: details
                width: Math.max(0, scopeScroll.width - 8)
                spacing: 8
                LabelText {
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    text: root.proposalState === "review_required" ? "规划建议，尚未剪辑" :
                          root.proposalState === "consent_required" ? "仅发送文字和所选素材时长、类型" :
                          root.proposalState === "clarify" ? "请明确目标与素材" :
                          root.proposalState === "stale" ? "范围变化，请重新确认" : "当前模型暂不支持"
                    color: Theme.secondary
                }
                AntReadOnlyText {
                    visible: root.proposalState === "consent_required" && root.disclosure.normal === true
                    Layout.fillWidth: true
                    text: root.disclosure.projectedText || ""
                }
                Repeater {
                    model: root.proposalState === "review_required" && !root.createReview.cycle ? root.reviewRows() : []
                    LabelText {
                        required property string modelData
                        Layout.fillWidth: true
                        wrapMode: Text.WrapAnywhere
                        text: modelData
                    }
                }
                Repeater {
                    model: root.proposalState === "review_required" ? (root.createReview.rows || []) : []
                    AntReadOnlyText {
                        required property string modelData
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        text: modelData
                    }
                }
                LabelText {
                    visible: root.proposalState === "review_required" && !!root.createReview.cycle
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    text: "需另行授权识别"
                    color: Theme.secondary
                }
                AntReadOnlyText {
                    visible: root.proposalState === "consent_required"
                    Layout.fillWidth: true
                    text: root.disclosure.model || ""
                }
                AntReadOnlyText {
                    visible: root.proposalState === "consent_required"
                    Layout.fillWidth: true
                    text: root.disclosure.endpoint || ""
                }
                LabelText {
                    visible: root.proposalState === "consent_required"
                    text: "选择素材（" + root.tokens.length + "/8）"
                }
                Repeater {
                    model: root.proposalState === "consent_required" ? (root.disclosure.rows || []) : []
                    AntCheckBox {
                        required property var modelData
                        required property int index
                        objectName: "readOnlyIntentSourceChoice-" + index
                        Layout.fillWidth: true
                        text: (checked ? (root.tokens.indexOf(modelData.token) + 1) + ". " : "") + (({"video":"视频","audio":"音频","subtitle":"字幕"})[modelData.kind] || "") + " · " + modelData.name
                        checked: root.tokens.includes(modelData.token)
                        enabled: root.disclosure.normal !== true && (checked || root.tokens.length < 8)
                        onToggled: root.choose(modelData.token, checked)
                    }
                }
                LabelText {
                    visible: root.proposalState === "consent_required"
                    Layout.fillWidth: true
                    text: "仅生成建议，不修改草稿"
                    color: Theme.secondary
                    wrapMode: Text.Wrap
                }
            }
        }
        RowLayout {
            Layout.fillWidth: true
            Item { Layout.fillWidth: true; Layout.minimumWidth: 0 }
            ActionButton {
                id: dismissButton
                objectName: "readOnlyIntentDismiss"
                text: "取消"
                onClicked: root.close()
            }
            ActionButton {
                objectName: "readOnlyIntentConfirm"
                text: root.proposalState === "review_required" ?
                    (root.createReview.cycle ? "只确认规划" : "确认规划") : "生成建议"
                enabled: !root.committing && !root.createApproved && (root.proposalState === "review_required" ||
                    (root.proposalState === "consent_required" && root.tokens.length > 0))
                onClicked: root.confirm()
            }
            ActionButton {
                objectName: "normalRoleCreate"
                visible: root.proposalState === "review_required" && !!root.createReview.cycle
                enabled: root.opened && !root.committing && !root.createApproved
                text: "创建草稿"
                primary: true
                onClicked: root.createDraft()
            }
        }
    }
}
