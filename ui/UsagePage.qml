import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

ColumnLayout {
    id: root
    objectName: "usagePage"
    spacing: 10
    property string period: "30"
    property var filters: ({ connection: "", model: "", project: "", operation: "", cache: "" })
    property string firstDate: ""
    property string lastDate: ""
    property var report: ({ rows: [], metrics: {}, coverage: {}, total: 0, page: 0, pages: 1 })
    property var choices: ({})
    property int requestedPage: 0
    property int requestId: 0
    property bool requestChoices: true
    property bool loading: false
    property string errorText: ""
    property string expandedRow: ""
    readonly property var stats: report.metrics || ({})
    readonly property var periods: [{key:"", name:"全部时间"}, {key:"0", name:"今天"}, {key:"7", name:"近 7 天"},
                                   {key:"30", name:"近 30 天"}, {key:"custom", name:"自定义日期"}]
    readonly property var cacheKinds: [{key:"local", name:"本地复用"}, {key:"frame", name:"画面复用"},
                                       {key:"server", name:"服务端命中"}, {key:"miss", name:"已记录零命中"},
                                       {key:"unknown", name:"缓存未记录"}]
    function operation(key) {
        return ({plan:"剪辑规划", guidance:"引导调整", analysis:"素材分析", test:"连接测试",
                    speech:"语音合成", audition:"音色试听", "@unknown":"未记录"})[key] || key || "未记录"
    }
    function pendingPlanStatus(row) {
        if (row.id !== "selected-plan/" + row.jobId) return ""
        if (row.selectedPlanState === "approved") return "派发未确认"
        if (row.selectedPlanState === "dispatched") return "送达未确认"
        return ""
    }
    function planStatus(row) {
        if (row.id !== "selected-plan/" + row.jobId) return ""
        switch (row.selectedPlanState) {
        case "approved": return "已批准，派发未确认"
        case "dispatched": return "本机已派发，送达未确认"
        case "response": return "已收到回包"
        case "refusal": return "已收到回包，编排结果无效"
        default: return ""
        }
    }
    function number(value) {
        return value === undefined || value === null ? "未记录" : Number(value).toLocaleString(Qt.locale(), "f", 0)
    }
    function saved(row) {
        if (row.savedInputTokens === undefined && row.savedOutputTokens === undefined) return undefined
        return Number(row.savedInputTokens || 0) + Number(row.savedOutputTokens || 0)
    }
    function pct(top, bottom) {
        return bottom > 0 && top !== undefined ? Math.round(1000 * top / bottom) / 10 + "%" : "未记录"
    }
    function cacheText(row) {
        const labels = []
        if (row.cached > 0) labels.push("服务端 " + number(row.cached) + " Token")
        if (row.localHits > 0) labels.push("本地 " + number(row.localHits) + " 次")
        if (row.cachedFrames > 0) labels.push("画面 " + number(row.cachedFrames) + " 帧")
        if (labels.length) return labels.join(" · ")
        return row.cached !== undefined || row.localHits !== undefined || row.cachedFrames !== undefined ? "零命中" : "未记录"
    }
    function dateText(date) { return Qt.formatDate(date, "yyyy-MM-dd") }
    function refresh(resetPage, withChoices) {
        if (resetPage) requestedPage = 0
        requestChoices = requestChoices || withChoices
        loading = true
        debounce.restart()
    }
    function fetch() {
        const f = Object.assign({}, filters)
        if (period === "custom") {
            f.from = firstDate
            f.through = lastDate
        } else if (period !== "") {
            const today = new Date(), start = new Date(today)
            start.setDate(start.getDate() - Math.max(0, Number(period) - 1))
            f.from = dateText(start)
            f.through = dateText(today)
        }
        requestId = studio.requestUsageReport(f, requestedPage, requestChoices)
        requestChoices = false
    }
    function setFilter(field, key) {
        filters = Object.assign({}, filters, { [field]: key })
        refresh(true, false)
    }
    function reset() {
        filters = {connection:"", model:"", project:"", operation:"", cache:""}
        period = "30"
        firstDate = ""
        lastDate = ""
        errorText = ""
        refresh(true, false)
    }
    function options(field, title) {
        let records = field === "cache" ? cacheKinds : (choices[({connection:"connections", model:"models", project:"projects", operation:"operations"})[field]] || [])
        return [{key:"", name:title}].concat(records.map(x => ({key:x.key, name:field === "operation" ? operation(x.key) : x.name})))
    }
    Component.onCompleted: refresh(false, true)
    Connections {
        target: studio
        function onUsageChanged() { root.refresh(false, true) }
        function onUsageReportReady(id, payload) {
            if (id !== root.requestId) return
            if (payload.choices) root.choices = payload.choices
            if (debounce.running) return
            root.loading = false
            root.errorText = payload.error || ""
            root.expandedRow = ""
            if (payload.error) {
                root.report = {rows: [], metrics: {}, coverage: {}, total: 0, page: 0, pages: 1}
                return
            }
            root.report = payload
            root.requestedPage = payload.page
            details.positionViewAtBeginning()
        }
    }
    Timer { id: debounce; interval: 45; onTriggered: root.fetch() }

    component Filter: AntComboBox {
        required property string field
        required property string label
        objectName: "usageFilter_" + field
        Layout.fillWidth: true
        Layout.preferredWidth: 160
        Layout.minimumWidth: 90
        textRole: "name"
        valueRole: "key"
        model: root.options(field, label)
        currentIndex: Math.max(0, model.findIndex(x => x.key === root.filters[field]))
        Accessible.name: label
        onActivated: i => root.setFilter(field, model[i].key)
    }
    component Metric: Rectangle {
        required property string label
        required property var amount
        required property string tip
        Layout.fillWidth: true
        Layout.preferredWidth: 130
        Layout.minimumWidth: 80
        Layout.preferredHeight: 60
        radius: 7
        color: Theme.inset
        ColumnLayout {
            anchors.fill: parent
            anchors.leftMargin: 12
            anchors.rightMargin: 9
            anchors.topMargin: 7
            anchors.bottomMargin: 6
            spacing: 0
            LabelText { text: parent.parent.label; color: Theme.secondary; font.pixelSize: 11; Layout.fillWidth: true }
            LabelText {
                text: root.number(parent.parent.amount)
                color: parent.parent.amount === undefined ? Theme.muted : Theme.text
                font.pixelSize: parent.parent.amount === undefined ? 15 : 18
                font.weight: Font.DemiBold
                Layout.fillWidth: true
            }
        }
        HoverHandler { id: hoveredMetric }
        ToolTip.visible: hoveredMetric.hovered
        ToolTip.delay: 350
        ToolTip.text: tip
    }
    function coverage(key) {
        return "已记录 " + number(report.coverage?.[key] || 0) + " / " + number(report.total || 0) + " 条"
    }

    GridLayout {
        Layout.fillWidth: true
        columns: 3
        columnSpacing: 8
        rowSpacing: 7
        AntComboBox {
            Layout.fillWidth: true
            Layout.preferredWidth: 160
            objectName: "usageDatePeriod"
            textRole: "name"; valueRole: "key"; model: root.periods
            currentIndex: root.periods.findIndex(x => x.key === root.period)
            Accessible.name: "时间范围"
            onActivated: i => {
                root.period = model[i].key
                if (root.period === "custom") {
                    if (!root.firstDate) root.firstDate = root.dateText(new Date())
                    if (!root.lastDate) root.lastDate = root.firstDate
                    first.text = root.firstDate
                    last.text = root.lastDate
                }
                root.refresh(true, false)
            }
        }
        Filter { field: "connection"; label: "全部连接" }
        Filter { field: "model"; label: "全部模型" }
        Filter { field: "project"; label: "全部项目" }
        Filter { field: "operation"; label: "全部操作" }
        Filter { field: "cache"; label: "全部缓存状态" }
    }
    RowLayout {
        visible: root.period === "custom"
        Layout.fillWidth: true
        LabelText { text: "从"; color: Theme.secondary }
        AntField {
            id: first
            objectName: "usageFromDate"
            Accessible.name: "开始日期"; placeholderText: "YYYY-MM-DD"; maximumLength: 10; Layout.fillWidth: true
            onAccepted: applyDates.clicked()
        }
        LabelText { text: "到"; color: Theme.secondary }
        AntField {
            id: last
            objectName: "usageThroughDate"
            Accessible.name: "结束日期"; placeholderText: "YYYY-MM-DD"; maximumLength: 10; Layout.fillWidth: true
            onAccepted: applyDates.clicked()
        }
        ActionButton {
            id: applyDates
            text: "应用日期"
            onClicked: {
                const iso = /^\d{4}-\d{2}-\d{2}$/
                if (!iso.test(first.text) || !iso.test(last.text)) {
                    root.errorText = "请输入完整的起止日期，格式为 YYYY-MM-DD"
                    return
                }
                root.firstDate = first.text
                root.lastDate = last.text
                root.refresh(true, false)
            }
        }
    }
    RowLayout {
        Layout.fillWidth: true
        LabelText {
            Layout.fillWidth: true
            text: root.errorText || (root.loading ? "读取中…" : root.number(root.report.total) +
                  (root.report.unconfirmedPlans > 0 ? " 条记录 · " + root.number(root.report.unconfirmedPlans) + " 条编排用量未确认" : " 条用量记录"))
            color: root.errorText ? Theme.danger : Theme.secondary
            font.pixelSize: 12
        }
        ActionButton { text: "重置筛选"; implicitHeight: Theme.controlSm; plain: true; onClicked: root.reset() }
    }
    RowLayout {
        spacing: 7
        Layout.fillWidth: true
        Metric { label: "输入 Token"; amount: root.stats.input; tip: root.coverage("input") }
        Metric { label: "输出 Token"; amount: root.stats.output; tip: root.coverage("output") }
        Metric { label: "服务端缓存 Token"; amount: root.stats.cached; tip: root.coverage("cached") }
        Metric { label: "估算节省 Token"; amount: root.saved(root.stats); tip: "按本地复用时保存的原请求输入和输出合计" }
    }
    Flow {
        Layout.fillWidth: true
        spacing: 16
        LabelText { text: (root.report.unconfirmedPlans > 0 ? "已记录请求  " : "模型请求  ") + root.number(root.stats.remoteRequests); font.pixelSize: 11; color: Theme.secondary }
        LabelText { text: "本地复用  " + root.number(root.stats.localHits); font.pixelSize: 11; color: Theme.secondary }
        LabelText { text: "计划命中率  " + root.pct(root.stats.planHits, root.stats.planHits + root.stats.planRequests); font.pixelSize: 11; color: Theme.secondary }
        LabelText { text: "输入缓存占比  " + root.pct(root.stats.pairedCached, root.stats.pairedInput); font.pixelSize: 11; color: Theme.secondary }
        LabelText { text: "语音字符  " + root.number(root.stats.ttsCharacters); font.pixelSize: 11; color: Theme.secondary }
    }
    Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: Theme.line }

    component Cell: LabelText {
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        font.pixelSize: 12
    }
    RowLayout {
        Layout.fillWidth: true
        Layout.leftMargin: 8; Layout.rightMargin: 8
        spacing: 8
        Cell { text: "时间"; Layout.preferredWidth: 100; color: Theme.secondary }
        Cell { text: "连接 / 模型"; Layout.preferredWidth: 150; color: Theme.secondary }
        Cell { text: "操作 / 项目"; Layout.preferredWidth: 140; color: Theme.secondary }
        Cell { text: "输入 / 输出"; Layout.preferredWidth: 105; color: Theme.secondary }
        Cell { text: "缓存"; Layout.preferredWidth: 102; color: Theme.secondary }
    }
    ListView {
        id: details
        objectName: "usageRows"
        Layout.fillWidth: true; Layout.fillHeight: true
        clip: true
        model: root.report.rows
        reuseItems: true
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: ScrollBar {}
        LabelText {
            anchors.centerIn: parent
            visible: !details.count && !root.loading && !root.errorText
            text: "暂无符合条件的用量记录"
            color: Theme.muted
        }
        delegate: Item {
            id: entry
            required property var modelData
            readonly property bool active: root.expandedRow === modelData.id
            readonly property string planStatus: root.planStatus(modelData)
            width: details.width
            height: entryLayout.implicitHeight
            clip: true
            property real reveal: active ? 1 : 0
            Behavior on reveal {
                enabled: !Theme.reduceMotion
                NumberAnimation { duration: Theme.disclosureMotionMs; easing.type: Easing.InOutSine }
            }
            component Pair: ColumnLayout {
                required property string firstLine
                required property string secondLine
                Layout.fillWidth: true; Layout.minimumWidth: 0; spacing: 2
                Cell { text: parent.firstLine }
                Cell { text: parent.secondLine; font.pixelSize: 11; color: Theme.secondary }
            }
            ColumnLayout {
                id: entryLayout
                width: parent.width
                spacing: 4
                ActionButton {
                    objectName: "usageDetailToggle-" + entry.modelData.id
                    Layout.fillWidth: true
                    Layout.preferredHeight: 46
                    plain: true
                    active: entry.active
                    Accessible.name: root.operation(entry.modelData.operation) + "，" + (entry.modelData.connectionName || "") +
                                     (entry.planStatus ? "，" + entry.planStatus : "") + "，查看明细"
                    onClicked: root.expandedRow = entry.active ? "" : entry.modelData.id
                    leftPadding: 8
                    rightPadding: 8
                    contentItem: RowLayout {
                    spacing: 8
                    Pair {
                        Layout.preferredWidth: 100
                        firstLine: entry.modelData.createdAt ? Qt.formatDateTime(new Date(entry.modelData.createdAt), "yyyy-MM-dd") : "未记录"
                        secondLine: entry.modelData.createdAt ? Qt.formatDateTime(new Date(entry.modelData.createdAt), "hh:mm:ss") : ""
                    }
                    Pair {
                        Layout.preferredWidth: 150
                        firstLine: entry.modelData.connectionName || ""
                        secondLine: entry.modelData.model === "@unknown" ? "未记录" : (entry.modelData.model || "")
                    }
                    Pair {
                        Layout.preferredWidth: 140
                        firstLine: root.operation(entry.modelData.operation)
                        secondLine: entry.modelData.projectName || ""
                    }
                    Cell {
                        Layout.preferredWidth: 105
                        text: root.pendingPlanStatus(entry.modelData) ||
                              (root.number(entry.modelData.input) + " / " + root.number(entry.modelData.output))
                    }
                    Cell { Layout.preferredWidth: 102; text: root.cacheText(entry.modelData) }
                    }
                }
                AntReadOnlyText {
                    id: detailText
                    objectName: "usageDetail-" + entry.modelData.id
                    visible: entry.reveal > 0
                    enabled: entry.active
                    opacity: entry.reveal
                    Layout.minimumHeight: 0
                    Layout.preferredHeight: implicitHeight * entry.reveal
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    Layout.leftMargin: 8; Layout.rightMargin: 8
                    maximumHeight: 132
                    color: Theme.secondary
                    text: (entry.planStatus ? entry.planStatus + "\n" : "") +
                          (entry.modelData.connectionName || "") + " · " + (entry.modelData.model === "@unknown" ? "未记录" : entry.modelData.model || "")
                          + " · " + (entry.modelData.projectName || "") + "\n模型请求 " + root.number(entry.modelData.remoteRequests)
                          + "　服务端缓存 Token " + root.number(entry.modelData.cached) + "　画面复用 " + root.number(entry.modelData.cachedFrames)
                          + " 帧　语音字符 " + root.number(entry.modelData.ttsCharacters) + "\n估算节省输入 Token " + root.number(entry.modelData.savedInputTokens)
                          + "　估算节省输出 Token " + root.number(entry.modelData.savedOutputTokens)
                }
            }
        }
    }
    RowLayout {
        Layout.fillWidth: true
        visible: root.report.pages > 1
        Item { Layout.fillWidth: true }
        ActionButton {
            text: "上一页"; implicitHeight: Theme.controlSm; enabled: root.requestedPage > 0
            onClicked: { root.requestedPage--; root.refresh(false, false) }
        }
        LabelText { text: (root.requestedPage + 1) + " / " + root.report.pages; color: Theme.secondary }
        ActionButton {
            text: "下一页"; implicitHeight: Theme.controlSm; enabled: root.requestedPage < root.report.pages - 1
            onClicked: { root.requestedPage++; root.refresh(false, false) }
        }
    }
}
