import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "PendingProposalFormat.js" as ProposalFormat

Rectangle {
    id: root
    required property var proposal
    required property bool currentProject
    required property bool canRequestApply
    signal previewRequested(string proposalId, var sourceControl)
    signal applyRequested(string proposalId)
    signal discardRequested(string proposalId)
    readonly property var firstChange: (proposal.changes || [])[0] || ({})
    readonly property bool pending: currentProject && proposal.state === "pending"
    readonly property bool verifying: currentProject && proposal.state === "verifying"
    readonly property bool stale: currentProject && proposal.state === "stale"
    objectName: "pendingProposalCard-" + (proposal.id || "")
    radius: Theme.controlRadius
    color: Theme.raised
    border.color: Theme.line
    implicitHeight: content.implicitHeight + 16
    height: implicitHeight

    ColumnLayout {
        id: content
        anchors.fill: parent
        anchors.margins: 8
        spacing: 4
        LabelText {
            objectName: "pendingProposalStatus"
            Layout.fillWidth: true
            text: ProposalFormat.stateTitle(root.proposal)
            color: root.stale ? Theme.warning : Theme.text
            font.weight: Font.DemiBold
            wrapMode: Text.Wrap
        }
        AntReadOnlyText {
            objectName: "pendingProposalTarget"
            visible: !!root.firstChange.clipId
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            maximumHeight: 36
            minimumHeight: 16
            color: Theme.text
            font.weight: Font.DemiBold
            text: visible ? ProposalFormat.targetLabel(root.firstChange) : ""
        }
        AntReadOnlyText {
            objectName: "pendingProposalSummary"
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            maximumHeight: 92
            minimumHeight: 16
            color: Theme.secondary
            text: ProposalFormat.time(root.proposal.durationBeforeMs) + " → " +
                ProposalFormat.time(root.proposal.durationAfterMs) +
                ((root.proposal.changes || []).length ? "\n" +
                 ProposalFormat.operationLabel(root.firstChange) + "\n" +
                 ProposalFormat.timing(root.firstChange) : "")
        }
        AntProgressBar {
            objectName: "pendingProposalVerification"
            visible: root.verifying
            Layout.fillWidth: true
            indeterminate: true
            implicitHeight: 4
        }
        AntReadOnlyText {
            objectName: "pendingProposalError"
            visible: !!root.proposal.error
            Layout.fillWidth: true
            maximumHeight: 64
            color: Theme.danger
            text: root.proposal.error || ""
        }
        RowLayout {
            objectName: "pendingProposalActions"
            Layout.fillWidth: true
            spacing: 4
            ActionButton {
                id: preview
                objectName: "previewPendingProposal-" + root.proposal.id
                Layout.fillWidth: true
                Layout.minimumWidth: Theme.controlSm
                text: "预览"
                enabled: root.pending
                onClicked: root.previewRequested(root.proposal.id, preview)
            }
            ActionButton {
                objectName: "applyPendingProposal-" + root.proposal.id
                Layout.fillWidth: true
                Layout.minimumWidth: Theme.controlSm
                primary: true
                primaryColor: Theme.accent
                text: "应用"
                enabled: root.pending && root.canRequestApply
                onClicked: root.applyRequested(root.proposal.id)
            }
            ActionButton {
                objectName: "discardPendingProposal-" + root.proposal.id
                Layout.fillWidth: true
                Layout.minimumWidth: Theme.controlSm
                text: "放弃"
                enabled: root.pending || root.verifying || root.stale
                onClicked: root.discardRequested(root.proposal.id)
            }
        }
    }
}
