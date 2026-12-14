import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

RowLayout {
    id: root
    required property string label
    required property real amount
    required property real minimum
    required property real maximum
    property real increment: 1
    property bool mixed: false
    property int decimals: 0
    property string suffix: ""
    property real pivot: NaN
    signal edited(real amount)
    spacing: 5
    function progress(n) {
        if (maximum <= minimum)
            return 0
        if (pivot > minimum && pivot < maximum)
            return n <= pivot ? .25 * (n - minimum) / (pivot - minimum) : .25 + .75 * (n - pivot) / (maximum - pivot)
        return (n - minimum) / (maximum - minimum)
    }
    function commit(position) {
        let n = minimum + position * (maximum - minimum)
        if (pivot > minimum && pivot < maximum)
            n = position <= .25 ? minimum + position / .25 * (pivot - minimum) : pivot + (position - .25) / .75 * (maximum - pivot)
        n = Math.max(minimum, Math.min(maximum, Number((Math.round(n / increment) * increment).toFixed(decimals))))
        if (mixed || Math.abs(n - amount) > Math.pow(10, -decimals) / 3)
            edited(n)
    }
    LabelText {
        text: root.label
        font.pixelSize: 11
        Layout.preferredWidth: 47
    }
    AntSlider {
        id: slider
        objectName: root.objectName + "Slider"
        Layout.fillWidth: true
        Layout.minimumWidth: Theme.controlSm
        implicitHeight: Theme.controlSm
        leftPadding: 5
        rightPadding: 5
        from: 0
        to: 1
        stepSize: 0
        value: root.progress(root.amount)
        indeterminate: root.mixed
        Behavior on value {
            enabled: studio.busy && !slider.pressed && !Theme.reduceMotion
            NumberAnimation { duration: 190; easing.type: Easing.OutCubic }
        }
        Accessible.name: root.label
        onPressedChanged: if (!pressed) root.commit(value)
        onMoved: if (!pressed) root.commit(value)
        // A keyboard step is expressed in the unit shown in the numeric field.
        Keys.onPressed: event => {
            if ([Qt.Key_Left, Qt.Key_Right, Qt.Key_Up, Qt.Key_Down].includes(event.key)) {
                const sign = event.key === Qt.Key_Left || event.key === Qt.Key_Down ? -1 : 1
                root.edited(Math.max(root.minimum, Math.min(root.maximum, root.amount + sign * root.increment)))
                event.accepted = true
            }
        }
    }
    InspectorNumber {
        objectName: root.objectName + "Number"
        Layout.preferredWidth: root.width < 260 ? Theme.numericFieldMinimum : Theme.numericFieldWidth
        label: root.label
        amount: root.amount
        mixed: root.mixed
        minimum: root.minimum
        maximum: root.maximum
        decimals: root.decimals
        increment: root.increment
        suffix: root.suffix
        onEdited: n => root.edited(n)
    }
}
