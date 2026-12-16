import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import Ant.Media 1.0

ColumnLayout {
    id: root
    property var normalRolePopupOwner: null
    required property Item dragProxy
    signal insert(string templateId)
    property string category: "全部"
    property bool animatedOnly: false
    spacing: 7

    function resetProjectView() {
        category = "全部"
        animatedOnly = false
        search.clear()
        grid.positionViewAtBeginning()
    }

    readonly property var matches: {
        const words = search.text.toLowerCase().trim().split(/\s+/).filter(Boolean)
        return StickerCatalog.templates.concat(studio.stickerPresets || []).filter(art => {
            const terms = (art.name + " " + art.category + " " + art.keywords).toLowerCase()
            return (category === "全部" || art.category === category)
                && (!animatedOnly || art.animated)
                && words.every(word => terms.includes(word))
        })
    }
    AntField {
        id: search
        objectName: "stickerSearch"
        Layout.fillWidth: true
        glyph: "homeSearch"
        placeholderText: "搜索贴纸"
        Accessible.name: placeholderText
    }
    RowLayout {
        Layout.fillWidth: true
        AntComboBox {
            normalRolePopupOwner: root.normalRolePopupOwner
            id: categories
            objectName: "stickerCategory"
            Layout.fillWidth: true
            Accessible.name: "贴纸分类"
            model: ["全部", "装饰", "标注", "表情", "文字", "信息", "我的贴纸"]
            currentIndex: model.indexOf(root.category)
            onActivated: index => root.category = model[index]
        }
        ActionButton {
            objectName: "stickerAnimatedFilter"
            text: "仅动态"
            active: root.animatedOnly
            Accessible.checkable: true
            Accessible.checked: active
            onClicked: root.animatedOnly = !root.animatedOnly
        }
    }
    GridView {
        id: grid
        objectName: "stickerGrid"
        Layout.fillWidth: true
        Layout.fillHeight: true
        clip: true
        cellWidth: width / Math.max(2, Math.floor(width / 82))
        cellHeight: 83
        model: root.matches
        onModelChanged: positionViewAtBeginning()
        ScrollBar.vertical: ScrollBar {}
        LabelText {
            anchors.centerIn: parent
            visible: grid.count === 0
            color: Theme.secondary
            text: "没有匹配的贴纸"
        }
        delegate: AbstractButton {
            id: card
            required property var modelData
            objectName: "stickerTemplate-" + modelData.id
            width: grid.cellWidth - 4
            height: grid.cellHeight - 4
            hoverEnabled: true
            text: modelData.name
            Accessible.name: text + (modelData.animated ? "，动态贴纸" : "，贴纸")
            Accessible.description: "点击添加到播放头，或拖到时间线"
            onClicked: root.insert(modelData.id)
            background: Rectangle {
                color: pointer.pressed ? Theme.pressed : card.hovered ? Theme.hover : Theme.inset
                border.color: card.visualFocus ? Theme.focus : Theme.line
                radius: Theme.controlRadius
            }
            StickerArt {
                id: sample
                anchors.top: parent.top
                anchors.margins: 2
                width: parent.width
                height: 55
                sticker: card.modelData.design || ({stickerId: card.modelData.id})
                property int playhead: 0
                readonly property bool playing: card.modelData.animated && (card.hovered || card.visualFocus) && !Theme.reduceMotion
                readonly property int entrance: sticker.stickerMotion >= 2 ? (sticker.stickerMotionMs || 600) : 0
                elapsedMs: playing ? playhead : (entrance || 120)
                NumberAnimation on playhead {
                    running: sample.playing
                    from: 0
                    to: sample.entrance ? sample.entrance + 550 : 1000
                    duration: to
                    loops: Animation.Infinite
                }
            }
            LabelText {
                anchors.top: parent.top
                anchors.right: parent.right
                anchors.margins: 4
                visible: card.modelData.animated
                text: "▶"
                font.pixelSize: 9
                color: Theme.secondary
            }
            LabelText {
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 5
                anchors.horizontalCenter: parent.horizontalCenter
                width: parent.width - 8
                horizontalAlignment: Text.AlignHCenter
                elide: Text.ElideRight
                text: card.text
                font.pixelSize: 11
            }
            MouseArea {
                id: pointer
                anchors.fill: parent
                cursorShape: drag.active ? Qt.ClosedHandCursor : Qt.PointingHandCursor
                drag.target: root.dragProxy
                drag.smoothed: false
                function positionProxy(x, y) {
                    const point = mapToItem(root.dragProxy.parent, x, y)
                    root.dragProxy.x = point.x
                    root.dragProxy.y = point.y
                }
                onPressed: mouse => {
                    root.dragProxy.draggedAssetId = ""
                    root.dragProxy.draggedTransitionId = ""
                    root.dragProxy.draggedStickerId = card.modelData.id
                    root.dragProxy.assetName = card.text
                    positionProxy(mouse.x, mouse.y)
                }
                drag.onActiveChanged: {
                    if (drag.active) root.dragProxy.Drag.start(Qt.CopyAction)
                }
                onReleased: mouse => {
                    if (!root.dragProxy.Drag.active) return
                    positionProxy(mouse.x, mouse.y)
                    root.dragProxy.Drag.drop()
                }
                onCanceled: if (root.dragProxy.Drag.active) root.dragProxy.Drag.cancel()
                onClicked: {
                    if (drag.active) return
                    card.forceActiveFocus(Qt.MouseFocusReason)
                    root.insert(card.modelData.id)
                }
            }
        }
    }
}
