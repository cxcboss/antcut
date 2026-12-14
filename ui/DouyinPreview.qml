import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import Ant.Media 1.0
import "PreviewTime.js" as PreviewTime

AntDialog {
    id: dialog
    objectName: "douyinPreviewDialog"
    required property real videoAspect
    required property var host
    property int simulationNotice: 0
    readonly property alias actionNotice: actionFeedback
    readonly property bool canRotate: videoAspect > 1
    property bool landscape: false
    readonly property bool wide: landscape && canRotate

    parent: Overlay.overlay
    anchors.centerIn: parent
    popupType: Popup.Item
    modal: true
    closePolicy: Popup.CloseOnEscape
    title: "抖音预览"
    width: Math.min(724, (parent?.width ?? 760) - 36)
    height: Math.min(758, (parent?.height ?? 802) - 36)
    padding: 16
    onAboutToShow: {
        landscape = false
        likeButton.checked = false
        followButton.checked = false
        saveButton.checked = false
        media.clearHoverPreview()
    }
    onCanRotateChanged: if (!canRotate) landscape = false

    function clock(ms) {
        const seconds = Math.floor(Math.max(0, ms) / 1000)
        return Math.floor(seconds / 60) + ":" + String(seconds % 60).padStart(2, "0")
    }

    header: Item {
        id: previewHeader
        implicitHeight: 54
        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: dialog.padding
            anchors.rightMargin: dialog.padding
            anchors.topMargin: 10
            LabelText {
                Layout.fillWidth: true
                text: dialog.title
                font.pixelSize: 18
                font.weight: Font.DemiBold
            }
            ActionButton {
                objectName: "douyinClose"
                text: "关闭"
                onClicked: dialog.close()
            }
        }
        // The user's simulated comment/share action belongs to this dialog.
        // Keep it in the otherwise empty middle of the header, away from the
        // phone action rail and close control. Background notices remain
        // independently suspended, including pending errors.
        NoticeCard {
            id: actionFeedback
            objectName: "douyinActionNotification"
            width: Math.min(236, Math.max(0, previewHeader.width - 256))
            x: (previewHeader.width - width) / 2
            y: Math.max(0, (previewHeader.height - height) / 2)
        }
    }

    component ScreenLabel: LabelText {
        color: "#f8fafc"
        Accessible.ignored: true
    }
    function showAction(action) {
        simulationNotice = actionFeedback.present(action, "info", 1350)
    }
    onClosed: {
        if (simulationNotice) actionFeedback.dismiss(simulationNotice)
        simulationNotice = 0
    }

    component PhoneAction: AbstractButton {
        id: action
        required property string symbol
        required property string countText
        readonly property bool active: checked
        hoverEnabled: true
        Accessible.name: text
        background: Rectangle {
            radius: 7
            color: action.down ? "#33ffffff" : action.hovered ? "#18ffffff" : "transparent"
            border.color: action.visualFocus ? "#9ce6cd" : "transparent"
        }
        contentItem: Column {
            spacing: Math.max(1, action.height * .04)
            RailIcon {
                anchors.horizontalCenter: parent.horizontalCenter
                width: action.width * .68
                height: width
                symbol: action.symbol
                ink: action.checked ? "#96e7c9" : "#f8fafc"
            }
            ScreenLabel {
                anchors.horizontalCenter: parent.horizontalCenter
                text: action.countText
                font.pixelSize: Math.max(8, action.width * .26)
                style: Text.Outline
                styleColor: "#99000000"
            }
        }
    }

    component RailIcon: Canvas {
        required property string symbol
        property color ink: "#f8fafc"
        onInkChanged: requestPaint()
        onWidthChanged: requestPaint()
        onHeightChanged: requestPaint()
        onPaint: {
            const pen = getContext("2d")
            pen.clearRect(0, 0, width, height)
            pen.save()
            pen.scale(width / 32, height / 32)
            pen.fillStyle = ink
            pen.shadowColor = "#99000000"
            pen.shadowBlur = 2
            pen.beginPath()
            if (symbol === "heart") {
                pen.moveTo(16, 30)
                pen.bezierCurveTo(11, 26, 2, 18, 2, 11)
                pen.bezierCurveTo(2, 3, 12, 2, 16, 9)
                pen.bezierCurveTo(21, 2, 30, 3, 30, 11)
                pen.bezierCurveTo(30, 18, 21, 26, 16, 30)
            } else if (symbol === "comment") {
                pen.moveTo(22, 25)
                pen.bezierCurveTo(9, 27, 2, 23, 2, 15)
                pen.bezierCurveTo(2, 1, 30, 1, 30, 15)
                pen.bezierCurveTo(30, 21, 27, 26, 22, 29)
            } else if (symbol === "star") {
                for (let n = 0; n < 10; ++n) {
                    const angle = n * Math.PI / 5 - Math.PI / 2
                    const radius = n % 2 ? 7 : 14
                    const x = 16 + Math.cos(angle) * radius
                    const y = 16 + Math.sin(angle) * radius
                    if (n === 0) pen.moveTo(x, y)
                    else pen.lineTo(x, y)
                }
            } else {
                pen.moveTo(19, 3)
                pen.quadraticCurveTo(20, 2, 22, 4)
                pen.lineTo(31, 13)
                pen.quadraticCurveTo(32, 15, 30, 16)
                pen.lineTo(22, 24)
                pen.quadraticCurveTo(19, 26, 19, 23)
                pen.lineTo(19, 20)
                pen.quadraticCurveTo(9, 19, 3, 28)
                pen.quadraticCurveTo(1, 30, 1, 26)
                pen.quadraticCurveTo(4, 13, 19, 10)
            }
            pen.closePath()
            pen.fill()
            if (symbol === "comment") {
                pen.shadowBlur = 0
                pen.fillStyle = "#35414a"
                for (const x of [10, 16, 22]) {
                    pen.beginPath()
                    pen.arc(x, 15, 1.35, 0, 2 * Math.PI)
                    pen.fill()
                }
            }
            pen.restore()
        }
    }

    component Guide: Rectangle {
        color: "#3a81e5c7"
        border.color: "#ba91eacd"
        Accessible.ignored: true
    }

    contentItem: ColumnLayout {
        spacing: 10
        Rectangle {
            id: stage
            Layout.fillWidth: true
            Layout.fillHeight: true
            radius: 9
            color: Theme.inset
            border.color: Theme.line
            Rectangle {
                anchors.fill: phone
                anchors.topMargin: 4
                anchors.bottomMargin: -4
                radius: phone.radius
                color: "#24000000"
            }
            Rectangle {
                id: phone
                objectName: "douyinPhone"
                readonly property real aspect: dialog.wide ? 19.5 / 9 : 9 / 19.5
                anchors.centerIn: parent
                width: Math.min(stage.width - 34, (stage.height - 32) * aspect)
                height: width / aspect
                radius: dialog.wide ? 23 : 28
                color: "#111419"
                border.color: "#5c636b"
                border.width: 2

                Rectangle {
                    id: screen
                    anchors.fill: parent
                    anchors.margins: 9
                    radius: phone.radius - 9
                    color: "#050607"

                    PreviewSurface {
                        anchors.fill: parent
                        visible: dialog.visible && media.durationMs > 0
                        engine: visible ? media : null
                    }
                    ScreenLabel {
                        anchors.centerIn: parent
                        visible: media.durationMs <= 0
                        text: "暂无预览"
                        color: "#c3cbd1"
                    }
                    Rectangle {
                        anchors.top: parent.top
                        width: parent.width
                        height: status.height + topNav.height + 28
                        visible: !dialog.wide
                        radius: screen.radius
                        color: Theme.previewChrome
                        Accessible.ignored: true
                    }
                    Rectangle {
                        anchors.bottom: parent.bottom
                        width: parent.width
                        height: dialog.wide ? 32 : screen.height - attribution.y + 28
                        radius: screen.radius
                        color: Theme.previewChrome
                        Accessible.ignored: true
                    }

                    Item {
                        objectName: "douyinSafeArea"
                        anchors.fill: parent
                        visible: safeAreaButton.checked
                        Accessible.ignored: true
                        Guide {
                            visible: !dialog.wide
                            anchors.left: parent.left
                            anchors.right: parent.right
                            height: topNav.y + topNav.height + 12
                            radius: 12
                        }
                        Guide {
                            anchors.bottom: parent.bottom
                            anchors.left: parent.left
                            anchors.right: parent.right
                            height: dialog.wide ? 16 : parent.height - attribution.y + 8
                            radius: 10
                        }
                        Guide {
                            visible: !dialog.wide
                            x: reactions.x - 5
                            y: reactions.y - 5
                            width: reactions.width + 10
                            height: reactions.height + 10
                            radius: 12
                        }
                        Guide {
                            visible: dialog.wide
                            anchors.left: parent.left
                            anchors.top: parent.top
                            anchors.bottom: parent.bottom
                            width: 13
                            radius: 6
                        }
                        Guide {
                            visible: dialog.wide
                            anchors.right: parent.right
                            anchors.top: parent.top
                            anchors.bottom: parent.bottom
                            width: 13
                            radius: 6
                        }
                    }

                    Item {
                        id: status
                        visible: !dialog.wide
                        anchors.top: parent.top
                        width: parent.width
                        height: 29
                        ScreenLabel {
                            anchors.verticalCenter: parent.verticalCenter
                            anchors.left: parent.left
                            anchors.leftMargin: 16
                            text: "9:41"
                            font.pixelSize: 10
                            font.weight: Font.DemiBold
                        }
                        Rectangle {
                            anchors.centerIn: parent
                            width: Math.min(54, parent.width * .23)
                            height: 12
                            radius: 6
                            color: "#090b0e"
                            border.color: "#38404a"
                        }
                        Rectangle {
                            anchors.verticalCenter: parent.verticalCenter
                            anchors.right: parent.right
                            anchors.rightMargin: 16
                            width: 17
                            height: 8
                            radius: 2
                            color: "transparent"
                            border.color: "#dfe5e8"
                            Rectangle {
                                anchors.fill: parent
                                anchors.margins: 2
                                radius: 1
                                color: "#dfe5e8"
                            }
                        }
                    }
                    Row {
                        id: topNav
                        visible: !dialog.wide
                        anchors.top: status.bottom
                        anchors.topMargin: 5
                        anchors.horizontalCenter: parent.horizontalCenter
                        spacing: 22
                        ScreenLabel { text: "关注"; color: "#d2d7dc"; font.pixelSize: 12 }
                        Column {
                            spacing: 4
                            ScreenLabel { text: "推荐"; font.pixelSize: 12; font.weight: Font.DemiBold }
                            Rectangle {
                                anchors.horizontalCenter: parent.horizontalCenter
                                width: 13
                                height: 2
                                radius: 1
                                color: "#a7ebd7"
                            }
                        }
                    }
                    RowLayout {
                        id: bottomNav
                        visible: !dialog.wide
                        anchors.bottom: homeBar.top
                        anchors.bottomMargin: 12
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.margins: 10
                        spacing: 3
                        Repeater {
                            model: ["首页", "朋友", "发布", "消息", "我"]
                            ScreenLabel {
                                required property string modelData
                                Layout.fillWidth: true
                                horizontalAlignment: Text.AlignHCenter
                                text: modelData
                                color: modelData === "首页" ? "#ffffff" : "#c8d0d6"
                                font.pixelSize: 11
                                font.weight: modelData === "首页" ? Font.DemiBold : Font.Normal
                            }
                        }
                    }
                    Rectangle {
                        id: homeBar
                        anchors.horizontalCenter: parent.horizontalCenter
                        anchors.bottom: parent.bottom
                        anchors.bottomMargin: 6
                        width: Math.min(90, parent.width * .36)
                        height: 3
                        radius: 2
                        color: "#dce2e6"
                    }
                    Column {
                        id: attribution
                        visible: !dialog.wide
                        anchors.left: parent.left
                        anchors.leftMargin: 13
                        anchors.bottom: bottomNav.top
                        anchors.bottomMargin: 18
                        spacing: 4
                        ScreenLabel { text: "@预览账号"; font.pixelSize: 11; font.weight: Font.DemiBold }
                        ScreenLabel { text: "作品文案"; font.pixelSize: 10 }
                    }
                    Column {
                        id: reactions
                        objectName: "douyinActionRail"
                        visible: !dialog.wide
                        anchors.right: parent.right
                        anchors.rightMargin: parent.width * .016
                        anchors.bottom: bottomNav.top
                        anchors.bottomMargin: parent.width * .09
                        width: parent.width * .12
                        spacing: parent.width * .02
                        readonly property real rowHeight: screen.width * .155
                        AbstractButton {
                            id: followButton
                            objectName: "douyinFollow"
                            width: reactions.width
                            height: reactions.rowHeight
                            checkable: true
                            text: checked ? "已关注" : "关注"
                            Accessible.name: text
                            background: null
                            contentItem: Item {
                                Rectangle {
                                    width: parent.width
                                    height: width
                                    anchors.top: parent.top
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    radius: width / 2
                                    color: "#496c79"
                                    border.color: followButton.visualFocus ? "#9ce6cd" : "#f8fafc"
                                    border.width: 1.5
                                    ScreenLabel {
                                        anchors.centerIn: parent
                                        text: "剪"
                                        font.pixelSize: parent.width * .43
                                    }
                                    Rectangle {
                                        width: parent.width * .48
                                        height: width
                                        radius: width / 2
                                        anchors.horizontalCenter: parent.horizontalCenter
                                        y: parent.height - height * .58
                                        color: followButton.checked ? "#296b58" : "#d45c70"
                                        ScreenLabel {
                                            anchors.centerIn: parent
                                            text: followButton.checked ? "✓" : "+"
                                            font.pixelSize: parent.width * .68
                                        }
                                    }
                                }
                            }
                        }
                        PhoneAction {
                            id: likeButton
                            objectName: "douyinLike"
                            width: reactions.width
                            height: reactions.rowHeight
                            symbol: "heart"
                            text: checked ? "已赞" : "点赞"
                            countText: checked ? "129" : "128"
                            checkable: true
                        }
                        PhoneAction {
                            objectName: "douyinComment"
                            width: reactions.width
                            height: reactions.rowHeight
                            symbol: "comment"
                            text: "评论"
                            countText: "12"
                            onClicked: dialog.showAction("评论预览")
                        }
                        PhoneAction {
                            id: saveButton
                            objectName: "douyinSave"
                            width: reactions.width
                            height: reactions.rowHeight
                            symbol: "star"
                            text: checked ? "已收藏" : "收藏"
                            countText: checked ? "47" : "46"
                            checkable: true
                        }
                        PhoneAction {
                            objectName: "douyinShare"
                            width: reactions.width
                            height: reactions.rowHeight
                            symbol: "share"
                            text: "转发"
                            countText: "8"
                            onClicked: dialog.showAction("转发预览")
                        }
                        Rectangle {
                            anchors.horizontalCenter: parent.horizontalCenter
                            width: reactions.width * .84
                            height: width
                            radius: width / 2
                            color: "#263037"
                            border.color: "#a8bbbf"
                            Accessible.ignored: true
                            Rectangle {
                                anchors.centerIn: parent
                                width: parent.width * .46
                                height: width
                                radius: width / 2
                                color: "#73a898"
                            }
                        }
                    }
                }
            }
        }

        RowLayout {
            spacing: 8
            Layout.fillWidth: true
            ActionButton {
                objectName: "douyinPlayback"
                glyph: media.playing ? "" : "editPlay"
                text: media.playing ? "Ⅱ" : ""
                hint: media.playing ? "暂停" : "播放"
                Accessible.name: hint
                enabled: media.durationMs > 0
                onClicked: media.playPause()
            }
            LabelText {
                objectName: "douyinPreviewTimecode"
                readonly property bool tracked: dialog.visible && PreviewTime.pausedTimeline(media)
                readonly property real frameMs: tracked ? PreviewTime.pausedPosition(media) : -1
                readonly property bool awaitingFrame: tracked && PreviewTime.awaiting(media, frameMs)
                readonly property string shownTime: !tracked ? dialog.clock(media.positionMs) :
                    frameMs >= 0 ? dialog.clock(frameMs) : "--:--"
                text: PreviewTime.presentation(shownTime, dialog.clock(media.durationMs), awaitingFrame)
                color: Theme.secondary
                font.pixelSize: Qt.platform.os === "windows" ? 12 : 11
            }
            AntSlider {
                Layout.fillWidth: true
                Accessible.name: "预览进度"
                enabled: media.durationMs > 0
                from: 0
                to: Math.max(1, media.durationMs)
                value: media.positionMs
                onPressedChanged: pressed ? media.beginScrub() : media.endScrub()
                onMoved: media.scrubTo(value)
            }
            ActionButton {
                id: safeAreaButton
                objectName: "douyinSafeAreaToggle"
                text: "安全区"
                glyph: "editFit"
                checkable: true
                active: checked
            }
            ActionButton {
                objectName: "douyinLandscape"
                text: "横屏观看"
                visible: dialog.canRotate && !dialog.wide
                onClicked: dialog.landscape = true
            }
            ActionButton {
                objectName: "douyinPortrait"
                text: "返回竖屏"
                visible: dialog.wide
                onClicked: dialog.landscape = false
            }
        }
    }
}
