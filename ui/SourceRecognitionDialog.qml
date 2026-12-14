import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

AntDialog {
    id: root
    objectName: "sourceRecognitionDialog"
    anchors.centerIn: Overlay.overlay
    modal: true
    title: composing ? "混合剪辑" : longMode ? "长视频画面识别" : "素材识别"
    width: Math.max(0, Math.min(480, Overlay.overlay.width - 32))
    height: Math.max(0, Math.min(520, Overlay.overlay.height - 32))
    standardButtons: Dialog.NoButton
    signal ordinaryDraftRequested()
    signal normalRoleClosed(string scope)
    property bool normalOwnerAvailable: false
    property bool popupCycleActive: false
    property string normalCycle: ""
    property string normalScope: ""
    property bool normalClosing: false
    property bool normalHandoff: false
    property bool normalUpdatePending: false
    property var normalView: ({})
    property var view: ({})
    property bool pickMode: false
    property var pickedIds: []
    readonly property bool choosing: pickMode && !preparing && !approving && !view.active && !view.paused
    readonly property bool pickedConsent: approving && consent.action === "selected"
    readonly property var reviewIds: pickedConsent ? (consent.selectedIds || []) : pickedIds
    function clearPicked(leaveMode) {
        pickedIds = []
        if (leaveMode) pickMode = false
    }
    function togglePicked(id, selected) {
        if (!choosing || !view.scopeHash) return
        const next = pickedIds.filter(function(key) { return key !== id })
        if (selected) next.push(id)
        pickedIds = next
    }
    readonly property var consent: studio.sourceRecognitionConsent || ({})
    readonly property bool preparing: consent.state === "preparing" || consent.state === "confirming"
    readonly property bool approving: consent.state === "ready"
    readonly property bool longFeature: studio.longSourceNativeUiEnabled === true
    property bool longMode: false
    property var longView: ({})
    readonly property var longConsent: studio.longSourceNativeConsent || ({})
    readonly property bool longPreparing: longConsent.state === "preparing" || longConsent.state === "confirming"
    readonly property bool longApproving: longConsent.state === "ready"
    readonly property var longCounts: longView.counts || ({})
    // This experimental screen is entirely opt-in. Neither recognition nor
    // a pre-existing model connection supplies an edit grant.
    readonly property bool mixedFeature: studio.mixedCompositionUiEnabled === true
    property var mixedView: ({})
    property bool composing: false
    property var pictureIds: []
    property string audioId: ""
    property string track: ""
    property string srtId: ""
    property string goal: ""
    property real gain: 1.0
    property string composeError: ""
    readonly property bool mixedEligible: mixedFeature && mixedView.eligible === true &&
                                           !!mixedView.queueId && !!mixedView.providerHost && !!mixedView.routeFingerprint && !!mixedView.model
    readonly property var pictures: eligibleRows("video")
    readonly property var audioChoices: [{name: "选择音频", assetId: ""}].concat(eligibleRows("audio"))
    readonly property var subtitleChoices: [{name: "选择字幕", assetId: ""}].concat(eligibleRows("subtitle"))
    readonly property bool canCompose: mixedEligible && pictureIds.length > 0 &&
                                       indexFor(audioChoices, audioId) > 0 &&
                                       (track === "voice" || track === "audio") &&
                                       indexFor(subtitleChoices, srtId) > 0 &&
                                       pictureIds.every(function(id) { return indexFor(pictures, id) >= 0 })

    function eligibleRows(kind) {
        return (mixedView.rows || []).filter(function(row) {
            return row.kind === kind && row.recognized === true && !!row.assetId && row.durationMs > 0
        })
    }
    function indexFor(items, id) {
        for (let i = 0; i < items.length; ++i) {
            if (items[i].assetId === id) return i
        }
        return -1
    }
    function scopeKey(value) {
        return JSON.stringify([value.eligible, value.queueId, value.providerHost, value.model, value.routeFingerprint,
            (value.rows || []).map(function(row) {
                return [row.assetId, row.name, row.kind, row.recognized, row.durationMs]
            })])
    }
    function resetCompose() {
        pictureIds = []
        audioId = ""
        track = ""
        srtId = ""
        gain = 1.0
        goal = ""
        composeError = ""
    }
    function refreshMixed() {
        const next = mixedFeature ? studio.mixedCompositionView() : ({})
        if (composing && scopeKey(next) !== scopeKey(mixedView)) {
            resetCompose()
            composeError = "素材已变化，请重新选择"
        }
        mixedView = next
        if (composing && !mixedEligible) {
            composing = false
            resetCompose()
        }
    }
    function beginComposition() {
        refreshMixed()
        if (!mixedEligible || preparing || approving || view.active) return
        resetCompose()
        composing = true
    }
    function submitComposition() {
        const key = scopeKey(mixedView)
        refresh()
        if (key !== scopeKey(mixedView) || !canCompose || !composing ||
            preparing || approving || view.active) return
        if (studio.submitMixedComposition(mixedView.queueId, pictureIds.slice(), audioId,
                                          track, gain, srtId, goal.trim(), mixedView.routeFingerprint)) {
            composing = false
            resetCompose()
            close()
        } else {
            composeError = "提交失败，请重新确认"
        }
    }
    function openForNormalRole(scope, cycle) {
        if (!normalOwnerAvailable || !cycle || !scope || studio.projectId !== scope || popupCycleActive || visible || normalCycle) return false
        normalCycle = cycle
        normalScope = scope
        normalClosing = false
        normalHandoff = false
        normalView = ({state: "opening"})
        open()
        return true
    }
    function closeNormal() {
        if (!normalCycle || normalClosing) return
        normalClosing = true
        // When an unrelated overlay takes focus after native publication,
        // release presentation only; do not stop the accepted planner.
        if (!normalOwnerAvailable && studio.retireNormalRoleRecognitionUi(normalCycle))
            normalHandoff = true
        if (!normalHandoff) studio.discardNormalRoleUi(normalCycle)
        close()
    }
    function refreshNormal() {
        if (!normalCycle || normalClosing || !popupCycleActive) return
        if (!normalOwnerAvailable || studio.projectId !== normalScope) {
            closeNormal()
            return
        }
        normalView = studio.normalRoleRecognitionUi(normalCycle)
        if (normalView.state === "handoff" && studio.retireNormalRoleRecognitionUi(normalCycle)) {
            normalHandoff = true
            normalClosing = true
            close()
        }
    }
    onNormalOwnerAvailableChanged: if (!normalOwnerAvailable && normalCycle) closeNormal()
    Component.onDestruction: if (normalCycle && typeof studio !== "undefined" && studio)
        studio.discardNormalRoleUi(normalCycle)

    function refresh() {
        if (!visible || normalCycle) return
        const next = studio.sourceRecognitionView()
        if (next.scopeHash !== view.scopeHash || next.active || next.paused) clearPicked(!!next.active || !!next.paused)
        view = next
        longView = longFeature ? studio.longSourceNativeView() : ({})
        refreshMixed()
    }
    onMixedFeatureChanged: updateSoon()
    onLongFeatureChanged: {
        if (!longFeature && longMode) {
            longMode = false
            studio.discardLongSourceRecognitionPreview()
        }
        updateSoon()
    }
    function updateSoon() {
        if (normalCycle) {
            if (normalUpdatePending) return
            normalUpdatePending = true
            const cycle = normalCycle
            Qt.callLater(() => {
                normalUpdatePending = false
                if (normalCycle === cycle) refreshNormal()
            })
        } else if (visible) Qt.callLater(refresh)
    }
    onAboutToShow: popupCycleActive = true
    onAboutToHide: {
        if (normalCycle) {
            normalClosing = true
            if (!normalHandoff) studio.discardNormalRoleUi(normalCycle)
        } else if (pickMode) studio.discardSourceRecognitionPreview()
    }
    onOpened: {
        if (normalCycle) {
            if (normalConsentBody.item) normalConsentBody.item.focusDismiss()
            if (!normalOwnerAvailable || studio.projectId !== normalScope || !studio.normalRoleRecognitionPopupOpened(normalCycle)) closeNormal()
            else refreshNormal()
            return
        }
        longMode = longFeature && studio.longSourceNativeView().active === true
        refresh()
    }
    onClosed: {
        popupCycleActive = false
        clearPicked(true)
        if (normalCycle) {
            const scope = normalScope
            if (!normalHandoff) studio.discardNormalRoleUi(normalCycle)
            normalCycle = ""
            normalScope = ""
            normalClosing = false
            normalHandoff = false
            normalView = ({})
            normalRoleClosed(scope)
            return
        }
        composing = false
        resetCompose()
        mixedView = ({})
        longMode = false
        longView = ({})
        studio.discardSourceRecognitionPreview()
        studio.discardLongSourceRecognitionPreview()
    }
    Connections {
        target: studio
        function onJobsChanged() { root.updateSoon() }
        function onProjectChanged() {
            if (root.normalCycle && studio.projectId !== root.normalScope) root.closeNormal()
            else root.updateSoon()
        }
        function onAssetCatalogChanged() { root.updateSoon() }
        function onSettingsChanged() { root.updateSoon() }
        function onConversationChanged() { root.updateSoon() }
        function onSourceRecognitionChanged() { root.updateSoon() }
    }

    function label(state) {
        switch (state) {
        case "waiting": return "待处理"
        case "outside": return "未选"
        case "running": return "识别中"
        case "processed": return "已处理"
        case "partial": return "部分"
        case "retry": return "需重试"
        case "unsupported": return "暂不支持"
        case "stale": return "待核对"
        default: return "待核对"
        }
    }
    function audioLabel(state) {
        switch (state) {
        case "estimated_cues":
        case "transcribed": return "原声估计"
        case "silence": return "静音"
        case "no_clear_words": return "无清晰原声"
        case "no_audio_track": return "无音轨"
        case "not_requested": return "未识别原声"
        default: return "原声待核对"
        }
    }

    // The same modal has a narrow, owner-bound consent presentation. There
    // is no Start/Resume/Mixed/Long control in this presentation.
    Loader {
        id: normalConsentBody
        anchors.fill: parent
        active: !!root.normalCycle
        sourceComponent: ColumnLayout {
            spacing: 8
            function focusDismiss() { normalDismiss.forceActiveFocus(Qt.PopupFocusReason) }
            Flickable {
                id: normalConsentScroll
                objectName: "normalRoleRecognitionScopeViewport"
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.minimumHeight: 0
                contentWidth: width
                contentHeight: normalConsentContent.implicitHeight
                boundsBehavior: Flickable.StopAtBounds
                clip: true
                ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
                ColumnLayout {
                    id: normalConsentContent
                    width: Math.max(0, normalConsentScroll.width - 8)
                    spacing: 8
                    LabelText {
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        text: ({
                            "opening": "正在核对素材",
                            "preparing": "正在核对素材",
                            "confirming": "正在确认权限",
                            "running": "正在识别",
                            "stale": "授权已失效",
                            "handoff": "正在编排"
                        })[root.normalView.state] || ""
                        visible: !!text
                        color: Theme.secondary
                    }
                    AntReadOnlyText {
                        objectName: "normalRoleRecognitionDestination"
                        visible: root.normalView.state === "ready"
                        Layout.fillWidth: true
                        text: "发送抽帧至 " + (root.normalView.providerHost || "") + " · " + (root.normalView.model || "")
                    }
                    LabelText {
                        objectName: "normalRoleRecognitionBudget"
                        visible: root.normalView.state === "ready"
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        text: (root.normalView.sourceCount || 0) + " 项 · 最多 " + (root.normalView.frameCap || 0) + " 帧 / " + (root.normalView.postCap || 0) + " 次请求"
                        color: Theme.secondary
                    }
                    LabelText {
                        objectName: "normalRoleRecognitionDisclosure"
                        visible: root.normalView.state === "ready"
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        text: "不发送音轨或字幕文件\n抽帧可能含画面文字"
                        color: Theme.secondary
                    }
                    Repeater {
                        model: root.normalView.state === "ready" ? (root.normalView.sources || []) : []
                        AntReadOnlyText {
                            required property string modelData
                            required property int index
                            objectName: "normalRoleRecognitionSourceRow-" + index
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            text: modelData
                        }
                    }
                }
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                Item { Layout.fillWidth: true; Layout.minimumWidth: 0 }
                ActionButton {
                    id: normalDismiss
                    objectName: "normalRoleRecognitionDismiss"
                    text: root.normalView.state === "running" ? "停止" : root.normalView.state === "stale" ? "关闭" : "取消"
                    enabled: !root.normalClosing
                    onClicked: root.closeNormal()
                }
                ActionButton {
                    objectName: "normalRoleRecognitionConfirm"
                    visible: root.normalView.state === "ready"
                    enabled: root.opened && !root.normalClosing
                    primary: true
                    text: "确认识别"
                    onClicked: {
                        // The native phase is consumed before the async recheck.
                        // Escape/cancel remains available during confirmation.
                        const cycle = root.normalCycle
                        if (cycle && root.opened && !root.normalClosing)
                            studio.confirmNormalRoleRecognitionUi(cycle)
                        root.refreshNormal()
                    }
                }
            }
        }
    }

    ColumnLayout {
        visible: !root.normalCycle && !root.composing && !root.longMode
        width: parent.width
        height: parent.height
        spacing: 8
        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            LabelText {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                text: root.view.paused ? "队列已暂停" : root.view.limitExceeded ? "批量上限 64 项" :
                    root.pickMode && root.view.routeAvailable ? "已选 " + root.reviewIds.length + " 项" :
                    root.view.scopeStale ? "识别范围已变化" :
                    !root.view.routeAvailable ? "请选择视觉模型" :
                    "已处理 " + (root.view.processed || 0) + " 项 · 部分 " + (root.view.partial || 0) + " 项"
                font.features: Theme.numericFontFeatures
                color: Theme.secondary
                objectName: "recognitionQueueSummary"
            }
            ActionButton {
                objectName: "ordinaryWholeDraftFromRecognition"
                visible: !root.pickMode && !root.view.paused && !root.view.selectedQueue && studio.ordinaryWholeSubmissionUiEnabled === true && !root.preparing && !root.approving &&
                    !root.view.active && !root.view.scopeStale && root.view.processed > 0 && root.view.total <= 8 &&
                    root.view.processed === root.view.total && !root.view.partial && studio.hasVisualAsset &&
                    (studio.project.clips || []).length === 0
                text: "去剪辑"
                onClicked: {
                    root.close()
                    Qt.callLater(() => root.ordinaryDraftRequested())
                }
            }
            ActionButton {
                objectName: "sourceRecognitionChoose"
                visible: !root.preparing && !root.approving && !root.view.active
                enabled: root.pickMode || !!root.view.canChoose
                text: root.pickMode ? "退出选择" : "选择素材"
                onClicked: {
                    studio.discardSourceRecognitionPreview()
                    if (root.pickMode) root.clearPicked(true)
                    else root.pickMode = true
                }
            }
            ActionButton {
                objectName: "longSourceRecognitionOpen"
                visible: !root.pickMode && !root.view.paused && root.longFeature && !root.preparing && !root.approving
                text: "长视频"
                onClicked: {
                    studio.discardSourceRecognitionPreview()
                    root.longMode = true
                    root.refresh()
                }
            }
        }
        AntProgressBar {
            Layout.fillWidth: true
            visible: !!root.view.active || root.preparing
            indeterminate: visible
        }
        ListView {
            id: rows
            objectName: "sourceRecognitionRows"
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            reuseItems: true
            model: root.pickedConsent ? (root.view.rows || []).filter(function(row) {
                return root.reviewIds.indexOf(row.assetId) >= 0
            }) : (root.view.rows || [])
            spacing: 4
            ScrollBar.vertical: ScrollBar {}
            delegate: RowLayout {
                id: recognitionRow
                required property var modelData
                width: ListView.view.width
                spacing: 8
                AntCheckBox {
                    objectName: "recognitionPick-" + recognitionRow.modelData.assetId
                    visible: root.pickMode || root.pickedConsent
                    Layout.preferredWidth: Theme.controlSm
                    Layout.preferredHeight: Theme.controlSm
                    enabled: root.choosing && recognitionRow.modelData.selectable === true
                    Accessible.name: recognitionRow.modelData.name || "未命名"
                    checked: root.reviewIds.indexOf(recognitionRow.modelData.assetId) >= 0
                    onClicked: root.togglePicked(recognitionRow.modelData.assetId, checked)
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    spacing: 4
                    LabelText {
                        objectName: "recognitionAssetName-" + modelData.assetId
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        text: modelData.name || "未命名"
                        elide: Text.ElideRight
                    }
                    LabelText {
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        visible: !!modelData.observed
                        font.pixelSize: 12
                        font.features: Theme.numericFontFeatures
                        color: Theme.secondary
                        text: modelData.observed ? modelData.observed.coverage === "decoded_pcm_interval_only" ?
                            "PCM " + modelData.observed.observedMs + "ms · " + root.audioLabel(modelData.observed.audio) :
                            modelData.observed.coverage === "authored_cue_union_only" ?
                            "字幕 " + modelData.observed.cues + " 条 · " + modelData.observed.observedMs + "ms" :
                            "抽帧 " + modelData.observed.frames + "/" + modelData.observed.plannedPoints +
                            " · " + root.audioLabel(modelData.observed.audio) : ""
                    }
                }
                LabelText {
                    objectName: "recognitionAssetState-" + modelData.assetId
                    text: root.label(modelData.state)
                    color: modelData.state === "processed" ? Theme.success :
                        modelData.state === "retry" ? Theme.danger :
                        modelData.state === "partial" || modelData.state === "stale" ? Theme.warning : Theme.secondary
                    font.pixelSize: 12
                }
            }
        }
        LabelText {
            Layout.fillWidth: true
            visible: !!root.view.processed || !!root.view.partial
            text: root.view.active ? "未观察区间未知" : "未观察区间未知 · 原片待核"
            color: Theme.secondary
            font.pixelSize: 12
        }
        ColumnLayout {
            visible: root.approving
            Layout.fillWidth: true
            spacing: 4
            LabelText {
                objectName: "sourceRecognitionConsentModel"
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                wrapMode: Text.WrapAnywhere
                elide: Text.ElideNone
                text: root.pickedConsent && root.consent.localKinds && !root.consent.videoCount ? "仅在本机识别" :
                    "发送抽帧至 " + (root.consent.providerHost || "") + " · " + (root.consent.model || "")
            }
            LabelText {
                Layout.fillWidth: true
                text: root.consent.localKinds ? (root.consent.videoCount || 0) + " 个视频 · " + (root.consent.audioCount || 0) + " 个本地音频 · " + (root.consent.subtitleCount || 0) + " 个字幕 · 本机处理" : (root.consent.sourceCount || 0) + " 个视频 · 原声本机处理"
                font.features: Theme.numericFontFeatures
                color: Theme.secondary
            }
            LabelText {
                objectName: "sourceRecognitionConsentBudget"
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: root.pickedConsent && root.consent.localKinds && !root.consent.videoCount ? "本次不发请求" :
                    (root.pickedConsent ? "重新识别 · 可发新请求 · " : "") +
                    "上限 " + (root.consent.frameCap || 0) + " 帧 / " + (root.consent.postCap || 0) + " 次请求"
                font.features: Theme.numericFontFeatures
                color: Theme.secondary
            }
        }
        LabelText {
            Layout.fillWidth: true
            visible: root.consent.state === "stale"
            text: "范围已变化，请重新确认"
            color: Theme.warning
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            ActionButton {
                objectName: "mixedCompositionEntry"
                visible: !root.pickMode && root.mixedEligible && !root.preparing && !root.approving && !root.view.active
                text: "混合剪辑"
                onClicked: root.beginComposition()
            }
            Item { Layout.fillWidth: true; Layout.minimumWidth: 0 }
            ActionButton {
                objectName: "sourceRecognitionDismiss"
                text: root.approving || root.preparing ? "取消" : "关闭"
                onClicked: {
                    if (root.approving || root.preparing) studio.discardSourceRecognitionPreview()
                    else root.close()
                }
            }
            ActionButton {
                objectName: "sourceRecognitionStart"
                visible: !root.preparing && !root.approving && !root.view.active && !root.view.paused
                enabled: root.pickMode ? !!root.view.canChoose && root.pickedIds.length > 0 : !!root.view.canStart
                text: root.pickMode ? "识别所选" : "识别全部"
                onClicked: {
                    if (root.pickMode) studio.prepareSelectedSourceRecognition(root.pickedIds, root.view.scopeHash)
                    else studio.prepareSourceRecognition("start")
                }
            }
            ActionButton {
                objectName: "sourceRecognitionResume"
                visible: !root.pickMode && !root.preparing && !root.approving && !!root.view.canResume
                primary: true
                text: "继续识别"
                onClicked: studio.prepareSourceRecognition("resume")
            }
            ActionButton {
                objectName: "sourceRecognitionConfirm"
                visible: root.approving
                primary: true
                text: root.consent.action === "compose" ? "识别并剪辑" : root.pickedConsent ? "仅识别所选" : "确认发送"
                enabled: !root.view.paused && (root.pickedConsent ? root.opened && root.pickMode && root.reviewIds.length > 0 : !root.pickMode)
                onClicked: studio.confirmSourceRecognition(root.consent.token)
            }
            ActionButton {
                objectName: "sourceRecognitionResumeQueue"
                visible: !!root.view.paused && !root.view.active && !root.preparing && !root.approving
                enabled: root.view.projectId === studio.projectId
                text: "继续队列"
                onClicked: {
                    root.clearPicked(true)
                    if (root.view.projectId === studio.projectId) studio.resumeQueue()
                    root.refresh()
                }
            }
            ActionButton {
                objectName: "sourceRecognitionStop"
                visible: !!root.view.active
                enabled: !!root.view.canStop
                text: "停止"
                onClicked: studio.stopSourceRecognition()
            }
        }
    }
    // Independent opt-in long-video page. Recorded processing counters
    // deliberately distinguish observed points from unknown intervals.
    ColumnLayout {
        visible: !root.normalCycle && root.longMode && !root.composing && root.longFeature
        anchors.fill: parent
        spacing: 8
        LabelText {
            Layout.fillWidth: true
            text: "画面抽帧 · 仅无音轨单视频流"
            color: Theme.secondary
        }
        LabelText {
            objectName: "longSourceRecognitionSummary"
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            font.features: Theme.numericFontFeatures
            text: "完整处理 " + (root.longCounts.complete || 0) + "/" + (root.longView.totalChunks || 0) + " 段  ·  部分 " + (root.longCounts.partial || 0) + " 段"
        }
        LabelText {
            Layout.fillWidth: true
            font.features: Theme.numericFontFeatures
            text: "抽帧 " + (root.longView.capturedPoints || 0) + "/" + (root.longView.totalPlannedSamplePoints || 0) +
                "  ·  请求预算 " + (root.longView.postBudgetConsumed || 0) + "/" + (root.longView.postBudgetCap || 0)
            color: Theme.secondary
        }
        LabelText {
            Layout.fillWidth: true
            text: "待处理 " + ((root.longCounts.queued || 0) + (root.longCounts.unbound || 0) + (root.longCounts.interrupted || 0)) +
                " 段  ·  待核对 " + ((root.longCounts.unknown || 0) + (root.longCounts.failed || 0) + (root.longCounts.unsupported || 0)) + " 段"
            font.features: Theme.numericFontFeatures
            color: Theme.secondary
        }
        AntProgressBar {
            Layout.fillWidth: true
            visible: !!root.longView.active || root.longPreparing
            indeterminate: visible
        }
        LabelText {
            Layout.fillWidth: true
            visible: root.longView.status === "stale" || root.longConsent.state === "stale"
            text: "范围已变化，请重新确认"
            color: Theme.warning
        }
        ColumnLayout {
            visible: root.longApproving
            Layout.fillWidth: true
            spacing: 4
            LabelText {
                objectName: "longSourceRecognitionConsentModel"
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                wrapMode: Text.WrapAnywhere
                elide: Text.ElideNone
                text: "发送抽帧至 " + (root.longConsent.providerHost || "") + " · " + (root.longConsent.model || "")
            }
            LabelText {
                objectName: "longSourceRecognitionConsentBudget"
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: (root.longConsent.videoCount || 0) + " 个视频 · " + (root.longConsent.chunkCount || 0) + " 段 · " +
                    (root.longConsent.samplePoints || 0) + " 帧 / 最多 " + (root.longConsent.worstCasePosts || 0) + " 次请求"
                color: Theme.secondary
                font.features: Theme.numericFontFeatures
            }
            LabelText {
                Layout.fillWidth: true
                visible: (root.longConsent.unsupportedNonVideo || 0) > 0
                text: (root.longConsent.unsupportedNonVideo || 0) + " 个非视频素材不处理"
                color: Theme.secondary
            }
        }
        LabelText {
            Layout.fillWidth: true
            visible: (root.longView.capturedPoints || 0) > 0
            text: "未观察时刻未知 · 原片待核"
            color: Theme.secondary
            font.pixelSize: 12
        }
        Item { Layout.fillHeight: true }
        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            ActionButton {
                text: "返回"
                onClicked: {
                    studio.discardLongSourceRecognitionPreview()
                    root.longMode = false
                    root.refresh()
                }
            }
            Item { Layout.fillWidth: true; Layout.minimumWidth: 0 }
            ActionButton {
                text: root.longPreparing || root.longApproving ? "取消" : "关闭"
                onClicked: {
                    if (root.longPreparing || root.longApproving) studio.discardLongSourceRecognitionPreview()
                    else root.close()
                }
            }
            ActionButton {
                objectName: "longSourceRecognitionStart"
                visible: !root.longPreparing && !root.longApproving && !root.longView.active && !root.longView.canResume
                enabled: !!root.longView.canStart
                text: "开始识别"
                onClicked: studio.prepareLongSourceRecognition("start")
            }
            ActionButton {
                objectName: "longSourceRecognitionResume"
                visible: !root.longPreparing && !root.longApproving && !!root.longView.canResume
                primary: true
                text: "继续识别"
                onClicked: studio.prepareLongSourceRecognition("resume")
            }
            ActionButton {
                objectName: "longSourceRecognitionConfirm"
                visible: root.longApproving
                primary: true
                text: "确认发送"
                onClicked: studio.confirmLongSourceRecognition(root.longConsent.token)
            }
            ActionButton {
                objectName: "longSourceRecognitionStop"
                visible: !!root.longView.active
                enabled: !!root.longView.canStop
                text: "停止"
                onClicked: studio.stopLongSourceRecognition()
            }
        }
    }
    // A separate page in the existing modal avoids nested-dialog focus and
    // Escape handling. Its scroll area keeps the explicit grant visible.
    ColumnLayout {
        visible: !root.normalCycle && root.composing
        anchors.fill: parent
        spacing: 8
        ScrollView {
            id: composeScroll
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            contentWidth: availableWidth
            ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
            ColumnLayout {
                width: composeScroll.availableWidth
                spacing: 8
                LabelText { text: "画面"; font.weight: Font.DemiBold }
                Repeater {
                    model: root.pictures
                    AntCheckBox {
                        required property var modelData
                        objectName: "mixedPicture-" + modelData.assetId
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        text: modelData.name || "未命名"
                        checked: root.pictureIds.indexOf(modelData.assetId) >= 0
                        onClicked: {
                            const next = root.pictureIds.filter(function(id) { return id !== modelData.assetId })
                            if (checked) next.push(modelData.assetId)
                            root.pictureIds = next
                        }
                    }
                }
                LabelText { text: "音频"; font.weight: Font.DemiBold }
                AntComboBox {
                    objectName: "mixedAudio"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    model: root.audioChoices
                    textRole: "name"
                    valueRole: "assetId"
                    currentIndex: Math.max(0, root.indexFor(root.audioChoices, root.audioId))
                    onActivated: root.audioId = currentValue
                }
                AntComboBox {
                    objectName: "mixedTrack"
                    Layout.fillWidth: true
                    model: [{name: "选择音轨", key: ""}, {name: "旁白轨", key: "voice"},
                            {name: "音频轨", key: "audio"}]
                    textRole: "name"
                    valueRole: "key"
                    currentIndex: root.track === "voice" ? 1 : root.track === "audio" ? 2 : 0
                    onActivated: root.track = currentValue
                }
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8
                    LabelText { text: "增益" }
                    AntSlider {
                        objectName: "mixedGain"
                        Layout.fillWidth: true
                        from: 0
                        to: 2.0
                        stepSize: 0.05
                        value: root.gain
                        onMoved: root.gain = value
                    }
                    LabelText { text: root.gain.toFixed(2) + "×" }
                }
                LabelText { text: "字幕（从 0 开始）"; font.weight: Font.DemiBold }
                AntComboBox {
                    objectName: "mixedSubtitle"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    model: root.subtitleChoices
                    textRole: "name"
                    valueRole: "assetId"
                    currentIndex: Math.max(0, root.indexFor(root.subtitleChoices, root.srtId))
                    onActivated: root.srtId = currentValue
                }
                AntField {
                    objectName: "mixedGoal"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    placeholderText: "画面目标（选填）"
                    maximumLength: 240
                    text: root.goal
                    onTextEdited: root.goal = text
                }
            }
        }
        LabelText {
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            color: Theme.secondary
            text: "发送所选画面摘要、语音估计及字幕原文"
        }
        LabelText {
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            elide: Text.ElideNone
            wrapMode: Text.WrapAnywhere
            text: (root.mixedView.providerHost || "") + " · " + (root.mixedView.model || "")
            color: Theme.secondary
            font.pixelSize: 12
        }
        LabelText {
            Layout.fillWidth: true
            visible: !!root.composeError
            color: Theme.warning
            text: root.composeError
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            Item { Layout.fillWidth: true }
            ActionButton {
                text: "返回"
                objectName: "mixedCancel"
                onClicked: { root.composing = false; root.resetCompose() }
            }
            ActionButton {
                text: "确认并生成"
                objectName: "mixedConfirm"
                primary: true
                enabled: root.canCompose
                onClicked: root.submitComposition()
            }
        }
    }

}
