import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

ColumnLayout {
    id: root
    property var normalRolePopupOwner: null
    property string mode: "music"
    property string submitted: ""
    property string loadedKind: ""
    readonly property bool online: mode === "music" || mode === "effect"
    readonly property var cachedIds: new Set(studio.cachedLibraryAudio.map(item => item.id))
    readonly property var rows: mode === "cached" ? studio.cachedLibraryAudio.filter(item => {
        const q = search.text.trim().toLowerCase()
        return !q || [item.title, item.creator, ...(item.scenes || []), ...(item.tags || [])]
            .some(text => String(text || "").toLowerCase().includes(q))
    }) : studio.libraryAudioRows
    required property bool canInsert
    spacing: 7

    function resetProjectView() {
        mode = "music"
        submitted = ""
        loadedKind = ""
        search.clear()
    }

    function submit(more = false) {
        if (!online) return
        if (!more) submitted = search.text.trim()
        loadedKind = mode
        studio.searchLibraryAudio(mode, submitted, more)
    }
    function selectMode(kind) {
        if (mode === kind) return
        studio.stopLibraryAudio()
        search.clear()
        mode = kind
        if (online) submit()
    }
    function durationLabel(ms) {
        if (ms < 10000) return (ms / 1000).toFixed(1) + " 秒"
        const seconds = Math.round(ms / 1000)
        return Math.floor(seconds / 60) + ":" + String(seconds % 60).padStart(2, "0")
    }
    onVisibleChanged: {
        if (visible && online && loadedKind !== mode) submit()
        if (!visible) studio.stopLibraryAudio()
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: 3
        Repeater {
            model: [["music", "音乐库"], ["effect", "音效库"], ["cached", "已缓存"], ["project", "项目音频"]]
            ActionButton {
                required property var modelData
                objectName: "audioLibraryTab-" + modelData[0]
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                implicitHeight: Theme.controlSm
                text: modelData[1]
                active: root.mode === modelData[0]
                plain: !active
                onClicked: root.selectMode(modelData[0])
            }
        }
    }
    RowLayout {
        visible: root.mode !== "project"
        Layout.fillWidth: true
        AntField {
            id: search
            objectName: "audioLibrarySearch"
            Layout.fillWidth: true
            glyph: "homeSearch"
            placeholderText: root.mode === "music" ? "搜索曲名、情绪、曲风"
                              : root.mode === "effect" ? "搜索脚步、转场、环境音" : "搜索已缓存音频"
            implicitHeight: Theme.controlSm
            selectByMouse: true
            onAccepted: root.submit()
        }
        ActionButton {
            visible: root.online
            text: "搜索"
            implicitHeight: Theme.controlSm
            enabled: !studio.libraryAudioSearching || search.text.trim() !== root.submitted
            onClicked: root.submit()
        }
    }
    RowLayout {
        visible: root.online
        Layout.fillWidth: true
        spacing: 3
        Repeater {
            model: root.mode === "music" ? ["轻快", "舒缓", "紧张", "电影感"] : ["转场", "冲击", "脚步", "雨声"]
            ActionButton {
                required property string modelData
                text: modelData
                active: root.submitted === modelData
                plain: !active
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                implicitHeight: Theme.controlSm
                onClicked: {
                    search.text = modelData
                    root.submit()
                }
            }
        }
    }

    ListView {
        id: results
        objectName: "audioLibraryResults"
        visible: root.mode !== "project"
        Layout.fillWidth: true
        Layout.fillHeight: true
        clip: true
        spacing: 3
        model: root.rows
        ScrollBar.vertical: ScrollBar {}
        delegate: Rectangle {
            id: card
            required property var modelData
            readonly property bool audition: studio.libraryAudioPreviewId === modelData.id
            readonly property bool cached: root.cachedIds.has(modelData.id)
            width: results.width - 7
            height: 52
            color: hover.hovered || audition ? Theme.hover : "transparent"
            radius: Theme.controlRadius
            HoverHandler { id: hover }
            RowLayout {
                anchors.fill: parent
                anchors.margins: 3
                spacing: 4
                ActionButton {
                    objectName: "audioLibraryPreview-" + card.modelData.id
                    glyph: card.audition ? "" : "editPlay"
                    text: card.audition ? (card.cached ? "■" : "…") : ""
                    hint: card.audition ? (card.cached ? "停止试听" : "正在下载试听") : "试听"
                    active: card.audition
                    plain: true
                    implicitHeight: Theme.controlSm
                    onClicked: studio.previewLibraryAudio(card.modelData.id)
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 2
                    LabelText {
                        Layout.fillWidth: true
                        text: card.modelData.title
                        textFormat: Text.PlainText
                        elide: Text.ElideRight
                        font.weight: Font.DemiBold
                    }
                    LabelText {
                        Layout.fillWidth: true
                        text: [root.durationLabel(card.modelData.durationMs),
                               ...(card.modelData.scenes || []).slice(0, 2),
                               card.modelData.license, root.online && card.cached ? "已缓存" : ""].filter(Boolean).join(" · ")
                        textFormat: Text.PlainText
                        elide: Text.ElideRight
                        font.pixelSize: 10
                        color: Theme.secondary
                    }
                }
                ActionButton {
                    objectName: "audioLibraryAdd-" + card.modelData.id
                    glyph: studio.libraryAudioAdding.includes(card.modelData.id) ? "" : "editPlus1"
                    text: studio.libraryAudioAdding.includes(card.modelData.id) ? "…" : ""
                    hint: "添加到播放头"
                    enabled: root.canInsert && !studio.libraryAudioAdding.includes(card.modelData.id)
                    plain: true
                    implicitHeight: Theme.controlSm
                    onClicked: studio.addLibraryAudio(card.modelData.id, media.positionMs)
                }
                ActionButton {
                    text: "···"
                    hint: "来源和授权"
                    plain: true
                    implicitHeight: Theme.controlSm
                    onClicked: trackMenu.open()
                    AntMenu {
                        id: trackMenu
                        normalRolePopupOwner: root.normalRolePopupOwner
                        AntMenuItem {
                            text: [card.modelData.creator, card.modelData.license,
                                   card.modelData.source === "freesound" ? "Freesound MP3" : "Jamendo"]
                                  .filter(Boolean).join(" · ")
                            enabled: false
                        }
                        AntMenuItem {
                            text: "复制署名"
                            onTriggered: studio.copyLibraryAudioCredit(card.modelData.id)
                        }
                        AntMenuItem {
                            text: "查看原始来源"
                            onTriggered: Qt.openUrlExternally(card.modelData.pageUrl)
                        }
                        AntMenuItem {
                            text: "查看授权"
                            onTriggered: Qt.openUrlExternally(card.modelData.licenseUrl)
                        }
                    }
                }
            }
        }
        footer: ActionButton {
            width: results.width - 7
            visible: root.online && studio.libraryAudioHasMore && results.count > 0
            height: visible ? 29 : 0
            text: "加载更多"
            plain: true
            enabled: !studio.libraryAudioSearching
            onClicked: root.submit(true)
        }
    }
    LabelText {
        visible: (root.mode !== "project" && results.count === 0 && (!root.online || !studio.libraryAudioHasMore))
                 || (root.online && (studio.libraryAudioSearching || studio.libraryAudioStatus.length > 0))
        Layout.fillWidth: true
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.Wrap
        font.pixelSize: 11
        color: Theme.secondary
        text: root.online && studio.libraryAudioSearching ? "正在搜索…" :
              root.online && studio.libraryAudioStatus ? studio.libraryAudioStatus :
              root.mode === "cached" && !search.text ? "暂无缓存音频" : "没有匹配的音频"
    }
    ActionButton {
        visible: root.online && results.count === 0 && studio.libraryAudioHasMore && !studio.libraryAudioSearching
        Layout.alignment: Qt.AlignHCenter
        text: "查看更多"
        plain: true
        onClicked: root.submit(true)
    }
}
