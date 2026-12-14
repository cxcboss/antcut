import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// One current-all-video affirmative action. This view only receives a
// public correlation generation; the one-shot authorization stays native.
AntDialog {
    id: root
    objectName: "ordinaryWholeDraftDialog"
    anchors.centerIn: Overlay.overlay
    modal: true
    closePolicy: Popup.CloseOnEscape
    title: "生成草稿"
    width: Math.max(0, Math.min(Theme.consentDialogMaximumWidth, Overlay.overlay.width - 32))
    height: Math.max(0, Math.min(generation > 0 ? Theme.consentDialogMaximumHeight : Theme.consentDialogCompactHeight, Overlay.overlay.height - 32))
    standardButtons: Dialog.NoButton

    required property string currentScope
    required property string currentGoal
    required property bool scopeReady
    required property bool allScopeAvailable
    signal submitted(string scope, string goal)
    signal dismissed(string scope)
    signal recognitionRequested()

    property string originScope: ""
    property string rawGoal: ""
    property var disclosure: ({})
    property string consentState: ""
    property real generation: 0
    property bool committing: false
    property bool openRecognitionAfterClose: false
    readonly property bool canConfirm: consentState === "consent_required" && generation > 0 &&
        !committing && scopeReady && allScopeAvailable && currentScope === originScope && currentGoal === rawGoal
    readonly property string statusMessage: ({
        "stale": "范围变化，请重新确认",
        "clarify": disclosure.reason === "semantic_constraints_unresolved" ? "请明确选段条件" : "请明确剪辑目标",
        "recognition_required": "请先识别当前素材",
        "unavailable": "当前范围不支持生成"
    })[consentState] || ""

    function openFor(scope, goal) {
        if (visible || !scopeReady || !allScopeAvailable || scope !== currentScope || goal !== currentGoal || !goal.trim()) return
        originScope = scope
        rawGoal = goal
        disclosure = studio.prepareOrdinaryWholeSubmissionUi(goal)
        generation = Number(disclosure.generation || 0)
        consentState = disclosure.state || "unavailable"
        openRecognitionAfterClose = false
        open()
    }
    function invalidate() {
        if (consentState === "stale" || consentState === "submitted" || committing) return
        consentState = "stale"
        studio.discardOrdinaryWholeSubmissionUi(generation)
    }
    function checkCurrent() {
        if (!visible || consentState === "stale" || consentState === "submitted" || committing) return
        if (!scopeReady || !allScopeAvailable || currentScope !== originScope || currentGoal !== rawGoal ||
            (consentState === "consent_required" &&
             !studio.ordinaryWholeSubmissionUiCurrent(rawGoal, generation))) invalidate()
    }
    function confirm() {
        checkCurrent()
        if (!canConfirm) return
        committing = true
        const outcome = studio.confirmOrdinaryWholeSubmissionUi(rawGoal, generation)
        if (outcome.state === "submitted") {
            consentState = "submitted"
            submitted(originScope, rawGoal)
            close()
        } else {
            if (outcome.reason) disclosure = outcome
            consentState = outcome.state || "stale"
        }
        committing = false
    }
    Component.onDestruction: {
        if (generation > 0 && typeof studio !== "undefined" && studio) studio.discardOrdinaryWholeSubmissionUi(generation)
    }
    onCurrentScopeChanged: checkCurrent()
    onCurrentGoalChanged: checkCurrent()
    onScopeReadyChanged: checkCurrent()
    onAllScopeAvailableChanged: checkCurrent()
    onOpened: {
        checkCurrent()
        dismissButton.forceActiveFocus(Qt.PopupFocusReason)
    }
    onClosed: {
        const priorScope = originScope
        const openRecognition = openRecognitionAfterClose
        studio.discardOrdinaryWholeSubmissionUi(generation)
        originScope = ""
        rawGoal = ""
        disclosure = ({})
        consentState = ""
        generation = 0
        committing = false
        openRecognitionAfterClose = false
        dismissed(priorScope)
        if (openRecognition) Qt.callLater(() => root.recognitionRequested())
    }
    Connections {
        target: studio
        function onOrdinaryWholeSubmissionUiChanged() { root.checkCurrent() }
    }
    Timer {
        interval: 1000
        repeat: true
        running: root.visible && root.consentState === "consent_required"
        onTriggered: root.checkCurrent()
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 12
        Flickable {
            id: consentScroll
            objectName: "ordinaryWholeConsentScroll"
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumHeight: 0
            clip: true
            contentWidth: width
            contentHeight: details.implicitHeight
            boundsBehavior: Flickable.StopAtBounds
            flickableDirection: Flickable.VerticalFlick
            interactive: contentHeight > height
            ScrollBar.vertical: ScrollBar {
                policy: consentScroll.contentHeight > consentScroll.height ? ScrollBar.AsNeeded : ScrollBar.AlwaysOff
            }
            ColumnLayout {
                id: details
                width: Math.max(0, consentScroll.width - 8)
                spacing: 8

                LabelText {
                    objectName: "ordinaryWholeScopeLabel"
                    visible: root.generation > 0
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    text: "全部已导入视频 · " + (root.disclosure.sourceCount || 0) + " 个"
                    font.pixelSize: 14
                    font.weight: Font.DemiBold
                    wrapMode: Text.Wrap
                    elide: Text.ElideNone
                }
                LabelText {
                    visible: root.generation > 0
                    Layout.fillWidth: true
                    text: "接收模型"
                    color: Theme.secondary
                    font.pixelSize: 12
                }
                AntReadOnlyText {
                    objectName: "ordinaryWholeModel"
                    visible: root.generation > 0
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    text: root.disclosure.model || ""
                }
                LabelText {
                    visible: root.generation > 0
                    Layout.fillWidth: true
                    text: "接收地址"
                    color: Theme.secondary
                    font.pixelSize: 12
                }
                AntReadOnlyText {
                    objectName: "ordinaryWholeEndpoint"
                    visible: root.generation > 0
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    text: root.disclosure.endpoint || ""
                }
                LabelText {
                    objectName: "ordinaryWholeDataDisclosure"
                    visible: root.generation > 0
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    text: "发送画面与原声摘要、剪辑目标"
                    font.pixelSize: 12
                    wrapMode: Text.Wrap
                    elide: Text.ElideNone
                    color: Theme.secondary
                }
                LabelText {
                    objectName: "ordinaryWholeBudgetDisclosure"
                    visible: root.generation > 0
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    text: "最多 " + (root.disclosure.maxRequests || 0) + " 次 · 不发送原片"
                    font.pixelSize: 12
                    wrapMode: Text.Wrap
                    elide: Text.ElideNone
                    color: Theme.secondary
                }
                LabelText {
                    visible: root.generation > 0
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    text: "不重新识别 · 不新增 · 不导出"
                    font.pixelSize: 12
                    wrapMode: Text.Wrap
                    elide: Text.ElideNone
                    color: Theme.secondary
                }
                LabelText {
                    visible: root.generation > 0
                    Layout.fillWidth: true
                    text: "剪辑目标"
                    color: Theme.secondary
                    font.pixelSize: 12
                }
                AntReadOnlyText {
                    objectName: "ordinaryWholeGoal"
                    visible: root.generation > 0
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    text: root.rawGoal
                    maximumHeight: Theme.draftCompactMaximum
                    font.pixelSize: 14
                }
                LabelText {
                    objectName: "ordinaryWholeStatus"
                    visible: !!root.statusMessage
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    text: root.statusMessage
                    wrapMode: Text.Wrap
                    elide: Text.ElideNone
                    color: root.consentState === "stale" ? Theme.warning : Theme.secondary
                    font.pixelSize: 14
                }
            }
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            Item { Layout.fillWidth: true; Layout.minimumWidth: 0 }
            ActionButton {
                id: dismissButton
                objectName: "ordinaryWholeDismiss"
                text: root.generation > 0 ? "取消" : "关闭"
                enabled: !root.committing
                onClicked: root.close()
            }
            ActionButton {
                objectName: "ordinaryWholeRecognize"
                visible: root.consentState === "recognition_required" && studio.sourceRecognitionUiEnabled
                text: "素材识别"
                onClicked: {
                    root.openRecognitionAfterClose = true
                    root.close()
                }
            }
            ActionButton {
                objectName: "ordinaryWholeConfirm"
                visible: root.generation > 0
                enabled: root.canConfirm
                primary: true
                primaryColor: Theme.accent
                text: "生成草稿"
                onClicked: root.confirm()
            }
        }
    }
}
