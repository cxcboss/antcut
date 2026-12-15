import QtQuick

// Observes the lifetime of an EXISTING overlay for the opt-in normal draft
// presenter. This never opens/closes the observed control or changes ESC.
QtObject {
    id: root
    property QtObject target: null
    property bool enabled: typeof studio !== "undefined" && !!studio && studio.normalRoleUiEnabled === true
    property bool nativeDialog: false
    property var popupScope: null
    property var registeredScope: null
    property bool held: false
    readonly property bool engaged: enabled && !!target && (held || target.visible === true)
    onTargetChanged: held = enabled && !!target && target.visible === true
    function syncScope() {
        if (registeredScope && registeredScope !== popupScope) registeredScope.hold(root, false)
        registeredScope = popupScope
        if (registeredScope) registeredScope.hold(root, engaged)
    }
    onEngagedChanged: syncScope()
    onPopupScopeChanged: syncScope()
    Component.onCompleted: syncScope()
    Component.onDestruction: if (registeredScope) registeredScope.hold(root, false)

    // Qt Quick Popup remains occupying its lane until actual closed,
    // independent of visible becoming false during an exit transition.
    readonly property Connections observer: Connections {
        target: root.enabled ? root.target : null
        ignoreUnknownSignals: true
        function onAboutToShow() { if (!root.nativeDialog) root.held = true }
        function onClosed() { if (!root.nativeDialog) root.held = false }
        // QtQuick.Dialogs native File/FolderDialog completes on accepted or
        // rejected, not arbitrary visible=false. These hosts close via those
        // user actions; no application-local popup behavior is replaced.
        function onVisibleChanged() {
            if (root.nativeDialog && root.target.visible) root.held = true
        }
        function onAccepted() { if (root.nativeDialog) root.held = false }
        function onRejected() { if (root.nativeDialog) root.held = false }
    }
}
