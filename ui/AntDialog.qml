import QtQuick
import QtQuick.Controls.Basic

Dialog {
    id: root
    padding: 20
    property bool acceptEnabled: true
    PopupEnter { target: root; duration: Theme.dialogMotionMs }
    focus: true
    dim: modal
    Overlay.modal: Rectangle { color: Theme.dark ? "#77000000" : "#40222A32" }
    palette: Theme.controlsPalette
    background: Rectangle {
        color: Theme.raised
        radius: 10
        border.color: Theme.line
    }
    header: LabelText {
        visible: root.title.length > 0
        text: root.title
        font.pixelSize: 18
        font.weight: Font.DemiBold
        leftPadding: 20
        rightPadding: 20
        topPadding: 17
        bottomPadding: 0
    }
    footer: DialogButtonBox {
        id: buttons
        alignment: Qt.AlignRight
        visible: root.standardButtons !== Dialog.NoButton
        background: null
        padding: 0
        leftPadding: 20
        rightPadding: 20
        bottomPadding: 16
        spacing: 7
        delegate: Button {
            id: command
            enabled: !affirmative || root.acceptEnabled
            opacity: enabled ? 1 : 0.48
            implicitHeight: 32
            implicitWidth: Math.max(70, implicitContentWidth + 24)
            property bool affirmative: DialogButtonBox.buttonRole === DialogButtonBox.AcceptRole
                                       || DialogButtonBox.buttonRole === DialogButtonBox.YesRole
            contentItem: LabelText {
                text: command.text
                horizontalAlignment: Text.AlignHCenter
                color: command.affirmative ? Theme.inverseText : Theme.text
            }
            background: Rectangle {
                radius: 6
                color: command.affirmative ? Theme.buttonFill(Theme.primary, command.down, command.hovered) : command.down ? Theme.pressed : command.hovered ? Theme.hover : Theme.control
                border.color: command.visualFocus ? Theme.focus : "transparent"
            }
        }
    }
    onAboutToShow: {
        let labels = [[Dialog.Ok, "确定"], [Dialog.Save, "保存"], [Dialog.Close, "关闭"], [Dialog.Cancel, "取消"], [Dialog.Yes, "删除"],
                      [Dialog.No, "取消"]]
        for (let pair of labels) {
            let button = standardButton(pair[0])
            if (button)
                button.text = pair[1]
        }
    }
}
