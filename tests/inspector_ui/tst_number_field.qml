import QtQuick
import QtTest
import "../../ui" as Ant

Item {
    width: 275
    height: 96

    Ant.InspectorNumber {
        id: number
        anchors.centerIn: parent
        width: 118
        amount: checkedValue
        label: "微调参数"
        minimum: -20
        maximum: 20
        decimals: 2
        increment: .25
        suffix: "°"
        property real checkedValue: 1.5
        onEdited: value => checkedValue = value
    }
    TestCase {
        name: "InspectorNumberInput"
        when: windowShown

        function test_fullHeightArrowsAndExactReturn() {
            const down = number.down.indicator
            const up = number.up.indicator
            compare(down.y, 0)
            compare(up.y, 0)
            compare(down.height, number.height)
            compare(up.height, number.height)
            verify(down.x < up.x)
            verify(number.contentItem.x + number.contentItem.width <= down.x)
            mouseClick(down, down.width / 2, 3)
            compare(number.checkedValue, 1.25)
            mouseClick(up, up.width / 2, up.height - 3)
            compare(number.checkedValue, 1.5)
            mouseClick(number.contentItem)
            number.contentItem.forceActiveFocus()
            number.contentItem.selectAll()
            inspectorFixture.enterText(number.contentItem, "-3.27")
            compare(number.checkedValue, 1.5)
            keyClick(Qt.Key_Return)
            compare(number.checkedValue, -3.27)
            mouseClick(up)
            compare(number.checkedValue, -3.02)
        }
    }
}
