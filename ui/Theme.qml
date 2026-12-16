pragma Singleton
import QtQuick
import QtCore

QtObject {
    id: theme
    readonly property bool reduceMotion: typeof studio !== "undefined" && !!studio.reduceMotion
    readonly property int menuMotionMs: 110
    readonly property int dialogMotionMs: 170
    readonly property int disclosureMotionMs: 220
    property string mode: "system"
    readonly property bool dark: mode === "dark" || (mode === "system" && Application.styleHints.colorScheme === Qt.Dark)

    readonly property color canvas: dark ? "#1A1C1F" : "#ECECEC"
    readonly property color surface: dark ? "#24272B" : "#FFFFFF"
    readonly property color raised: dark ? "#303439" : "#FFFFFF"
    readonly property color inset: dark ? "#1C1E21" : "#F6F7F8"
    readonly property color control: dark ? "#35393E" : "#F0F2F4"
    readonly property color hover: dark ? "#40464C" : "#E7EBEE"
    readonly property int libraryGutter: 24
    readonly property int projectTileWidth: 196
    readonly property int projectTilePreview: 108
    readonly property int projectRowHeight: 52
    readonly property int projectTileHeight: projectTilePreview + projectRowHeight + 8
    readonly property int controlSm: 32
    readonly property int numericFieldMinimum: 112
    readonly property int numericFieldWidth: 128
    readonly property int captionInputMaximum: 128
    readonly property int controlRadius: 6
    readonly property int menuMaximumWidth: 480
    readonly property int menuMaximumHeight: 320
    readonly property int consentDialogMaximumWidth: 440
    readonly property int consentDialogMaximumHeight: 440
    readonly property int consentDialogCompactHeight: 180
    readonly property int diagnosticMaximumHeight: 88
    readonly property int noticeTopClearance: 104
    // Popup overlay has its own stacking context. Transient menus own pointer/ESC above notices.
    readonly property int noticeLayer: 400
    readonly property int transientMenuLayer: 410
    readonly property var numericFontFeatures: ({"tnum": 1})
    readonly property int inspectorMinimumWidth: 256
    readonly property int playerCompactWidth: 320
    readonly property int workbenchMinimumWidth: 620
    readonly property int workbenchWideThreshold: 920
    readonly property int compactToolsWidth: 280
    readonly property int previewMinimumWidth: 320
    readonly property int draftCompactMaximum: 132
    readonly property int draftMaximum: 200
    readonly property color pressed: dark ? "#545C64" : "#CAD2D8"
    function buttonFill(base, down, over) {
        if (!down && !over) return base
        const darkBase = base.r * .21 + base.g * .72 + base.b * .07 < .5
        const component = darkBase ? 1 : 0
        return Qt.tint(base, Qt.rgba(component, component, component, down ? .26 : .10))
    }
    readonly property color selected: dark ? "#44372B" : "#F8E8D2"
    readonly property color line: dark ? "#3D4248" : "#D9DDE1"
    readonly property color strongLine: dark ? "#626C75" : "#ADB7BF"
    readonly property color text: dark ? "#EFF2F5" : "#22272D"
    readonly property color secondary: dark ? "#C4CBD2" : "#535E68"
    readonly property color muted: dark ? "#A6B0BA" : "#5F6A74"
    readonly property color disabled: dark ? "#78828C" : "#87919B"
    readonly property color primary: dark ? "#E1E6EB" : "#252A2F"
    readonly property color inverseText: dark ? "#1B1F22" : "#FFFFFF"
    readonly property color accent: dark ? "#ED9C40" : "#E78815"
    readonly property color accentText: dark ? "#261B0D" : "#261B0D"
    readonly property color focus: dark ? "#ED9C40" : "#95540A"
    readonly property color danger: dark ? "#FFACA4" : "#A53531"
    readonly property color success: dark ? "#8CD5A9" : "#286542"
    readonly property color warning: dark ? "#F4CD86" : "#82550B"
    // Phone chrome belongs to the simulated player, independent of the
    // workspace theme. One uniform translucent solid keeps white labels
    // legible on both dark and bright source frames without gradients.
    readonly property color previewChrome: "#BF080C10"
    // Fullscreen controls use a high-contrast dark overlay independently
    // of workspace appearance. Keep state colors and spacing in one place.
    readonly property color previewFullscreenCanvas: "#08090B"
    readonly property color previewFullscreenChrome: "#DF181B20"
    readonly property color previewFullscreenBorder: "#70FFFFFF"
    readonly property color previewControlInk: "#FFFFFF"
    readonly property color previewControlRest: "#18FFFFFF"
    readonly property color previewControlHover: "#25FFFFFF"
    readonly property color previewControlPressed: "#45FFFFFF"
    readonly property color previewControlSelected: "#33FFFFFF"
    readonly property color previewControlFocus: "#FFFFFF"
    readonly property int previewControlsHeight: 48
    readonly property int previewControlsMaximumWidth: 540
    readonly property int previewControlsOuterMargin: 16
    readonly property int previewControlsBottomMargin: 24
    readonly property int previewControlsInset: 8
    readonly property int previewControlsEndInset: 16
    readonly property int previewControlsGap: 8
    readonly property int previewControlsRadius: 14

    readonly property Palette controlsPalette: Palette {
        window: theme.canvas
        windowText: theme.text
        base: theme.inset
        alternateBase: theme.surface
        text: theme.text
        button: theme.control
        buttonText: theme.text
        light: theme.raised
        midlight: theme.hover
        mid: theme.line
        dark: theme.strongLine
        shadow: theme.strongLine
        brightText: theme.inverseText
        highlight: theme.accent
        highlightedText: theme.accentText
        accent: theme.accent
        placeholderText: theme.muted
        link: theme.accent
        linkVisited: theme.accent
        toolTipBase: theme.primary
        toolTipText: theme.inverseText
        disabled.windowText: theme.disabled
        disabled.text: theme.disabled
        disabled.buttonText: theme.disabled
        disabled.highlight: theme.control
        disabled.highlightedText: theme.disabled
    }

    readonly property Settings preferences: Settings {
        category: "Appearance"
        location: typeof studio !== "undefined" ? (studio.appearanceSettingsUrl || "") : ""
    }
    property bool initialized: false
    function validMode(value) {
        return value === "system" || value === "light" || value === "dark"
    }
    function applyAppearance() {
        // Qt's Cocoa integration applies the override to NSApp. Reset restores macOS tracking.
        Application.styleHints.colorScheme = mode === "dark" ? Qt.Dark : mode === "light" ? Qt.Light : Qt.Unknown
    }
    Component.onCompleted: {
        const stored = preferences.value("mode", "system")
        mode = validMode(stored) ? stored : "system"
        initialized = true
        applyAppearance()
    }
    onModeChanged: {
        if (!initialized)
            return
        if (!validMode(mode)) {
            mode = "system"
            return
        }
        applyAppearance()
        preferences.setValue("mode", mode)
        preferences.sync()
    }
}
