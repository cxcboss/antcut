pragma Singleton
import QtQuick
import QtCore

QtObject {
    id: theme
    readonly property bool reduceMotion: typeof studio !== "undefined" && !!studio.reduceMotion
    property string mode: "system"
    readonly property bool dark: mode === "dark" || (mode === "system" && Application.styleHints.colorScheme === Qt.Dark)

    readonly property color canvas: dark ? "#1A1C1F" : "#EFF0F2"
    readonly property color surface: dark ? "#24272B" : "#FFFFFF"
    readonly property color raised: dark ? "#303439" : "#FFFFFF"
    readonly property color inset: dark ? "#1C1E21" : "#F6F7F8"
    readonly property color control: dark ? "#35393E" : "#F0F2F4"
    readonly property color hover: dark ? "#40464C" : "#E7EBEE"
    readonly property int controlRadius: 6
    readonly property color pressed: dark ? "#545C64" : "#CAD2D8"
    function buttonFill(base, down, over) {
        if (!down && !over) return base
        const darkBase = base.r * .21 + base.g * .72 + base.b * .07 < .5
        const component = darkBase ? 1 : 0
        return Qt.tint(base, Qt.rgba(component, component, component, down ? .26 : .10))
    }
    readonly property color selected: dark ? "#30473F" : "#DFE9E7"
    readonly property color line: dark ? "#3D4248" : "#D9DDE1"
    readonly property color strongLine: dark ? "#626C75" : "#ADB7BF"
    readonly property color text: dark ? "#EFF2F5" : "#22272D"
    readonly property color secondary: dark ? "#C4CBD2" : "#535E68"
    readonly property color muted: dark ? "#A6B0BA" : "#65707A"
    readonly property color disabled: dark ? "#78828C" : "#87919B"
    readonly property color primary: dark ? "#E1E6EB" : "#252A2F"
    readonly property color inverseText: dark ? "#1B1F22" : "#FFFFFF"
    readonly property color accent: dark ? "#77D5B8" : "#086653"
    readonly property color accentText: dark ? "#102D24" : "#FFFFFF"
    readonly property color focus: dark ? "#80DBBF" : "#187A68"
    readonly property color danger: dark ? "#FFACA4" : "#A53531"
    readonly property color success: dark ? "#8CD5A9" : "#286542"
    readonly property color warning: dark ? "#F4CD86" : "#82550B"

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
        location: typeof studio !== "undefined" && studio.dataPath
                  ? "file://" + studio.dataPath.split("/").map(encodeURIComponent).join("/") + "/appearance.ini"
                  : ""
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
