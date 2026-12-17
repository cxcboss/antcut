import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

Panel {
    id: root
    required property var host
    signal stopRequested()
    signal ordinaryRecognitionRequested()
    signal normalRoleRecognitionRequested(string scope, string cycle)
    property bool ordinaryAllScopeAvailable: true
    property bool otherNormalRoleModalActive: false
    property bool selectedPlanBlockedByEditor: false
    NormalRolePopupScope { id: normalChatMenus; watchBatchChoice: root.projectChat }
    readonly property bool normalRoleLocalOverlay: normalOrdinaryDraft.engaged || normalChatMenus.engaged
    readonly property bool normalRoleCompetingOverlay: otherNormalRoleModalActive || normalRoleLocalOverlay || selectedPlanModalOpen
    readonly property bool normalRoleReviewShortcutLock: normalReviewCycleActive || readOnlyIntentLoader.item?.transferringNormalRole === true
    onNormalRoleCompetingOverlayChanged: {
        if (studio.normalRoleUiEnabled === true && normalRoleCompetingOverlay) discardPendingNormalReview()
    }
    onVisibleChanged: {
        if (!visible && tailReview?.proposal) tailReview.reset()
        if (studio.normalRoleUiEnabled === true && !visible) discardPendingNormalReview()
    }
    NormalRolePopupFence { id: normalOrdinaryDraft; target: ordinaryDraftLoader.item }
    readonly property bool legacyDraftModalOpen: ordinaryDraftLoader.item?.visible === true || readOnlyIntentLoader.item?.visible === true
    readonly property bool ordinaryDraftModalOpen: legacyDraftModalOpen || selectedPlanModalOpen
    readonly property bool selectedPlanModalOpen: selectedPlanLoader.item?.cycleActive === true || batchChoice.ticket !== null
    readonly property bool selectedPlanEntryVisible: projectChat && activeScope && studio.selectedPlanAvailable === true
    readonly property bool selectedPlanOwnerAvailable: projectChat && visible && activeScope && scopeReady && host.active === true &&
        !selectedPlanBlockedByEditor && !legacyDraftModalOpen && !normalReviewCycleActive &&
        !normalRoleLocalOverlay && !studio.attachments.length
    readonly property bool planChoiceReady: selectedPlanEntryVisible && selectedPlanOwnerAvailable &&
        !submitting && !studio.busy && !pausedJob.id && !hasQueuedMessages &&
        !queuePaused && !studio.attachments.length && !draft.inputMethodComposing && !!draft.text.trim()
    readonly property bool canOpenSelectedPlan: planChoiceReady && !selectedPlanModalOpen
    readonly property bool canSuggestBatch: planChoiceReady && ordinaryAllScopeAvailable &&
        !pendingNormalReviewJob && !normalRoleReviewShortcutLock && !normalChatMenus.engaged && !styleSuggestions.visible
    readonly property bool normalReviewCycleActive: readOnlyIntentLoader.item?.cycleActive === true
    readonly property bool readOnlyIntentEntryVisible: projectChat && activeScope &&
        studio.readOnlyIntentProposalUiEnabled === true && studio.hasVisualAsset &&
        (studio.project.clips || []).length === 0
    readonly property bool ordinaryDraftEntryVisible: projectChat && activeScope &&
        studio.ordinaryWholeSubmissionUiEnabled === true && studio.hasVisualAsset &&
        (studio.project.clips || []).length === 0

    // Stable list outside individual chat-message delegates: survives a cold
    // reopen and history paging without requiring an old assistant message.
    property var proposalBackend: studio
    signal proposalPreviewRequested(string proposalId, var sourceControl)
    property int proposalRevisionTick: 0
    readonly property var proposals: {
        // Proposal state is derived from current document revision as well as
        // the job. A same-project manual write may not emit jobsChanged.
        const revision = proposalRevisionTick
        return activeScope && projectChat && typeof proposalBackend.pendingProposals !== "undefined"
            ? proposalBackend.pendingProposals.filter(p => p.projectId === scopeKey) : []
    }
    ListModel { id: proposalRows }
    // jobsChanged can include progress for another project. Reuse a card by
    // id and only rewrite changed payloads, preserving focus and scroll.
    function syncProposalRows() {
        if (!proposalRows) return
        const ids = new Set(proposals.map(p => p.id))
        for (let i = proposalRows.count - 1; i >= 0; --i)
            if (!ids.has(proposalRows.get(i).proposalId)) proposalRows.remove(i)
        for (let i = 0; i < proposals.length; ++i) {
            const p = proposals[i], payload = JSON.stringify(p)
            if (i >= proposalRows.count || proposalRows.get(i).proposalId !== p.id) {
                let found = i
                while (found < proposalRows.count && proposalRows.get(found).proposalId !== p.id) ++found
                if (found === proposalRows.count) {
                    proposalRows.insert(i, {proposalId: p.id, payload: payload})
                    continue
                }
                proposalRows.move(found, i, 1)
            }
            if (proposalRows.get(i).payload !== payload) proposalRows.setProperty(i, "payload", payload)
        }
    }
    onProposalsChanged: syncProposalRows()
    function requestProposalApply(id) {
        if (!activeScope || !projectChat || proposalBackend.busy) return
        const p = proposals.find(p => p.id === id && p.state === "pending")
        if (p) proposalBackend.applyPendingProposal(id)
    }
    function requestProposalDiscard(id) {
        if (!activeScope || !projectChat) return
        const p = proposals.find(p => p.id === id && ["pending", "verifying", "stale"].includes(p.state))
        if (p) proposalBackend.discardPendingProposal(id)
    }
    readonly property alias resultAnchor: assistantIcon
    property bool projectChat: host.editing
    readonly property bool activeScope: projectChat === host.editing
    readonly property var latestProjectJob: projectChat && activeScope
        ? studio.jobs.find(j => j.projectId === scopeKey && j.scope === scopeKey && !j.manager && !j.batch) : null
    readonly property bool canRetryJob: latestProjectJob?.status === "failed" && !latestProjectJob.filmNoEdits &&
        !studio.busy && !pausedJob.id && !hasQueuedMessages
    readonly property bool retryFilmCheck: canRetryJob && latestProjectJob.filmVersion === 1 && latestProjectJob.stage === "filmCheck"
    property var pausedJob: studio.activeJobsView.find(j => j.status === "paused" && (projectChat ? j.projectId === studio.project.id : j.scope === "home")) || ({})
    property string scopeKey: studio.projectId || "home"
    // Restore the small draft synchronously for the new scope. History can
    // still coalesce to the next event-loop turn without exposing A's old
    // draft, messages, or actions as part of B.
    property bool scopeInitialized: false
    property string draftScope: ""
    property string displayedScope: ""
    readonly property bool scopeReady: activeScope && draftScope === scopeKey
    readonly property bool historyReady: activeScope && displayedScope === scopeKey
    property var expandedMessages: ({})
    property double currentClock: Date.now()
    property int historyCount: 0
    property bool hasEarlier: false
    property bool hasQueuedMessages: false
    property bool queuePaused: false
    property bool submitting: false
    readonly property int historyPageSize: 30
    property int historyLimit: historyPageSize
    property var liveMessages: []
    component DisclosureMotion: NumberAnimation {
        duration: Theme.disclosureMotionMs
        easing.type: Easing.InOutSine
    }
    property bool checklistOpen: false
    readonly property var film: {
        const observed = studio.activeJobsView
        return root.projectChat && root.scopeReady && root.scopeKey !== "home" && observed.some(job =>
            job.filmVersion === 1 && job.scope === root.scopeKey) ? studio.filmProgress() : ({})
    }
    FilmDialog { id: filmDialog; host: root.host; owner: root }

    readonly property var activeStyle: root.host.styleSnapshot.find(style => style.id === studio.activeStyleId) || ({})
    readonly property string styleStarterPrompt: "按照选择的风格剪辑视频"
    readonly property bool showStyleStarter: projectChat && scopeKey !== "home" && historyCount === 0 && liveMessages.length === 0
    readonly property bool hasStarterVideo: showStyleStarter && ((studio.project.clips || []).some(clip =>
        clip.track === "video" && !clip.disabled && (clip.opacity ?? 1) > 0) || studio.hasVisualAsset || studio.attachments.some(attachment =>
        attachment.role !== "reference" && (attachment.kind === "video" || attachment.kind === "directory")))
    readonly property var plans: activeScope && !projectChat ? studio.homePlans : []
    readonly property var attachmentRoles: [["auto", "自动识别"], ["source", "主素材"], ["reference", "参考"],
        ["music", "音乐"], ["subtitles", "字幕"], ["script", "文案"]]
    property bool plansExpanded: true
    property bool mentionDismissed: false
    readonly property var mention: projectChat || mentionDismissed ? null :
        draft.text.slice(0, draft.cursorPosition).match(/@([^\s@，,。！？：:「」]{0,28})$/)
    readonly property var matchingStyles: mention ?
        root.host.styleSnapshot.filter(style => style.name.toLowerCase().includes(mention[1].toLowerCase())).slice(0, 6) : []
    property bool historyDirty: true
    property bool liveDirty: true
    property bool restoringDraft: false
    readonly property int columnWidth: Math.max(0, Math.min(width - 32, 660))
    readonly property bool compact: columnWidth < 260

    ListModel { id: messageRows }
    Connections {
        target: studio
        function onTailRequestReady(proposal) {
            if (!root.projectChat || !root.submitting || !root.scopeReady || !root.visible) return
            tailReview.goal = draft.text
            tailReview.proposal = proposal
        }
        function onProjectChanged() {
            if (root.projectChat) root.proposalRevisionTick++
        }
        function onConversationChanged() {
            if (!root.activeScope) return
            root.historyDirty = true
            if (!refreshThread.running) refreshThread.start()
        }
        function onJobsChanged() {
            if (!root.activeScope || !root.projectChat) return
            root.liveDirty = true
            if (!refreshThread.running) refreshThread.start()
        }
    }
    Timer { id: refreshThread; interval: 50; onTriggered: root.refreshMessages() }
    function refreshMessages() {
        const readHistory = historyDirty
        const readLive = liveDirty
        historyDirty = false
        liveDirty = false
        let entries = []
        let firstRow = historyCount
        if (readHistory) {
            const page = activeScope ? studio.messagePage(historyLimit) : ({messages: []})
            entries = page.messages
            historyCount = entries.length
            hasEarlier = !!page.hasEarlier
            hasQueuedMessages = !!page.hasQueued
            queuePaused = !!page.queuePaused
            firstRow = 0
        }
        if (readLive)
            liveMessages = activeScope && projectChat ? studio.activeAssistantMessages : []
        if (!readHistory && !readLive) return

        // Progress updates touch only the live rows after the saved conversation.
        entries = entries.concat(liveMessages)
        const desired = new Set(entries.map(entry => entry.id))
        for (let i = messageRows.count - 1; i >= firstRow; --i)
            if (!desired.has(messageRows.get(i).messageId)) messageRows.remove(i)
        for (let i = 0; i < entries.length; ++i) {
            const row = firstRow + i
            const entry = entries[i]
            const progress = entry.progress ?? -1
            const payload = JSON.stringify(entry, (key, value) => key === "progress" ? undefined : value)
            if (row >= messageRows.count || messageRows.get(row).messageId !== entry.id) {
                let existing = row + 1
                while (existing < messageRows.count && messageRows.get(existing).messageId !== entry.id) ++existing
                if (existing === messageRows.count || row >= messageRows.count) {
                    messageRows.insert(row, {messageId: entry.id, payload: payload, progressValue: progress})
                    continue
                }
                messageRows.move(existing, row, 1)
            }
            const saved = messageRows.get(row)
            if (saved.payload !== payload) messageRows.setProperty(row, "payload", payload)
            if (saved.progressValue !== progress) messageRows.setProperty(row, "progressValue", progress)
        }
    }
    function resetDraftScope() {
        if (!scopeInitialized) return
        if (activeScope && draftScope === scopeKey) return
        draftScope = ""
        restoringDraft = true
        if (draft.inputMethodComposing) {
            Qt.inputMethod.reset()
            draft.focus = false
        }
        draft.text = activeScope ? studio.draft() : ""
        restoringDraft = false
        draftScope = activeScope ? scopeKey : ""
    }
    function scheduleScopeRefresh() {
        if (!scopeInitialized) return
        displayedScope = ""
        resetDraftScope()
        queuePaused = false
        historyDirty = true
        liveDirty = true
        scopeReset.restart()
    }
    onScopeKeyChanged: { filmDialog.close(); checklistOpen = false; discardPendingNormalReview(); scheduleScopeRefresh() }
    onActiveScopeChanged: { if (!activeScope) discardPendingNormalReview(); scheduleScopeRefresh() }
    onScopeReadyChanged: if (!scopeReady) discardPendingNormalReview()
    Component.onCompleted: {
        scopeInitialized = true
        syncProposalRows()
        scheduleScopeRefresh()
    }
    Timer {
        id: scopeReset
        interval: 0
        onTriggered: {
            root.displayedScope = ""
            refreshThread.stop()
            messageRows.clear()
            root.expandedMessages = ({})
            root.historyLimit = root.historyPageSize
            root.historyDirty = true
            root.liveDirty = true
            root.refreshMessages()
            conversation.showLatest()
            root.displayedScope = root.activeScope ? root.scopeKey : ""
        }
    }
    function setExpanded(id, expanded) {
        expandedMessages = Object.assign({}, expandedMessages, {[id]: expanded})
    }
    Timer {
        interval: 1000
        running: root.visible && root.liveMessages.some(message => message.planning)
        repeat: true
        triggeredOnStart: true
        onTriggered: root.currentClock = Date.now()
    }
    function focusDraft() { draft.forceActiveFocus() }
    function attachmentLabel(attachment) {
        const kind = ({
            "project": "项目", "folder": "文件夹", "video": "视频", "audio": "音频",
            "image": "图片", "directory": "文件夹", "subtitle": "字幕", "text": "文档"
        })[attachment.kind] || "文件"
        const role = attachment.role && attachment.role !== "auto"
            ? (attachmentRoles.find(entry => entry[0] === attachment.role)?.[1] || "") : ""
        return kind + (attachment.name ? " · " + attachment.name : "") + (role ? " · " + role : "")
    }
    function insertStyle(style) {
        if (!style || !mention) return
        const end = draft.cursorPosition
        const start = end - mention[0].length
        draft.remove(start, end)
        draft.insert(start, "@「" + style.name + "」 ")
        draft.forceActiveFocus()
    }
    function submitMessage(text, fromDraft) {
        if (submitting || !scopeReady || selectedPlanModalOpen || !text.trim()) return
        submitting = true
        const submittedScope = scopeKey
        try {
            if (!studio.send(text)) return
            if (scopeKey !== submittedScope) {
                // Native routing accepted a different workspace. Its
                // separate composer already belongs to that project.
                refreshMessages()
                return
            }
            // Generic Chat's local ordinary scope clarification does not
            // create permission. Preserve the exact input so the user can
            // deliberately choose Create Draft without retyping.
            const needsOrdinaryScope = root.projectChat && studio.takeOrdinaryWholeChatScopeClarification()
            const normalScope = root.projectChat ? studio.takeNormalDraftIntentScopePrompt() : ({})
            const needsNormalScope = normalScope.state === "consent_required"
            if (needsNormalScope && readOnlyIntentLoader.item)
                readOnlyIntentLoader.item.openFor(scopeKey, text.trim(), normalScope)
            if (fromDraft && !needsOrdinaryScope && !needsNormalScope) {
                restoringDraft = true
                draft.clear()
                restoringDraft = false
            } else if (draft.text.length) {
                studio.setDraft(draft.text)
            }
            refreshMessages()
            conversation.showLatest()
        } finally {
            submitting = false
        }
    }
    function requestSelectedPlan() {
        if (canOpenSelectedPlan) selectedPlanLoader.item?.present(scopeKey, draft.text)
    }
    Loader {
        id: selectedPlanLoader
        active: root.projectChat
        sourceComponent: SelectedPicturePlan {
            currentProject: root.scopeKey
            currentGoal: draft.text
            ownerWindow: root.host
            ownerAvailable: root.selectedPlanOwnerAvailable
            onFinishedPlan: (project, goal, applied) => {
                if (!root.scopeReady || root.scopeKey !== project || draft.text !== goal) return
                if (applied) {
                    // Native clears matching durable draft on acceptance. Leave a
                    // different or newer compose buffer untouched.
                    root.restoringDraft = true
                    draft.clear()
                    root.restoringDraft = false
                    root.refreshMessages()
                    conversation.showLatest()
                }
                if (!root.selectedPlanOwnerAvailable || root.host.active !== true) return
                const planner = selectedPlanLoader.item
                const closedEpoch = planner?.epoch
                const focusAtClose = root.host.activeFocusItem
                Qt.callLater(() => {
                    if (root.host.active === true && root.selectedPlanOwnerAvailable && !root.ordinaryDraftModalOpen &&
                            planner && selectedPlanLoader.item === planner && planner.epoch === closedEpoch &&
                            root.scopeKey === project && root.host.activeFocusItem === focusAtClose)
                        draft.forceActiveFocus(Qt.PopupFocusReason)
                })
            }
        }
    }
    function requestOrdinaryDraft() {
        if (selectedPlanModalOpen || !ordinaryDraftEntryVisible || !scopeReady || submitting || studio.busy ||
            !ordinaryAllScopeAvailable || !!pausedJob.id || hasQueuedMessages || studio.attachments.length || draft.inputMethodComposing || !draft.text.trim()) return
        if (ordinaryDraftLoader.item) ordinaryDraftLoader.item.openFor(scopeKey, draft.text)
    }
    // The default-off workflow adds no hidden dialog or controls at
    // startup; only the project composer can load this explicit consent.
    Loader {
        id: ordinaryDraftLoader
        active: root.projectChat && studio.ordinaryWholeSubmissionUiEnabled === true
        sourceComponent: OrdinaryWholeDraftDialog {
            currentScope: root.scopeKey
            currentGoal: draft.text
            scopeReady: root.scopeReady
            allScopeAvailable: root.ordinaryAllScopeAvailable
            onSubmitted: (scope, goal) => {
                // Native submit clears only this project's accepted draft.
                // A newly switched/changed composer is never wiped.
                if (!root.scopeReady || root.scopeKey !== scope || draft.text !== goal) return
                root.restoringDraft = true
                draft.clear()
                root.restoringDraft = false
                root.refreshMessages()
                conversation.showLatest()
            }
            onDismissed: scope => {
                if (root.scopeReady && root.scopeKey === scope) draft.forceActiveFocus(Qt.PopupFocusReason)
            }
            onRecognitionRequested: root.ordinaryRecognitionRequested()
        }
    }
    property string pendingNormalReviewJob: ""
    property string pendingNormalReviewScope: ""
    function discardPendingNormalReview() {
        const job = pendingNormalReviewJob
        pendingNormalReviewJob = ""
        pendingNormalReviewScope = ""
        if (job) studio.discardNormalDraftIntentReview(job)
    }
    function openPendingNormalReview() {
        if (!pendingNormalReviewJob) return
        if (root.selectedPlanModalOpen || !root.scopeReady || !root.activeScope ||
            root.scopeKey !== pendingNormalReviewScope || !readOnlyIntentLoader.item ||
            (studio.normalRoleUiEnabled === true && (!root.visible || normalRoleCompetingOverlay))) {
            discardPendingNormalReview()
            return
        }
        if (readOnlyIntentLoader.item.cycleActive) return
        const job = pendingNormalReviewJob
        pendingNormalReviewJob = ""
        pendingNormalReviewScope = ""
        if (ordinaryDraftLoader.item?.visible === true || !readOnlyIntentLoader.item.openReview(root.scopeKey, job))
            studio.discardNormalDraftIntentReview(job)
    }
    function requestReadOnlyIntent() {
        if (selectedPlanModalOpen || !readOnlyIntentEntryVisible || !scopeReady || submitting || studio.busy ||
            !!pausedJob.id || hasQueuedMessages || studio.attachments.length || draft.inputMethodComposing || !draft.text.trim()) return
        if (readOnlyIntentLoader.item) readOnlyIntentLoader.item.openFor(scopeKey, draft.text)
    }
    Loader {
        id: readOnlyIntentLoader
        active: root.projectChat && (studio.readOnlyIntentProposalUiEnabled === true || studio.normalDraftIntentEnabled === true)
        sourceComponent: ReadOnlyIntentProposalDialog {
            currentScope: root.scopeKey
            currentGoal: draft.text
            scopeReady: root.scopeReady && (studio.normalRoleUiEnabled !== true || root.visible)
            normalOverlayAvailable: studio.normalRoleUiEnabled !== true || !root.normalRoleCompetingOverlay
            onRecognitionAfterReviewClosed: (scope, cycle) => {
                if (root.visible && root.scopeReady && root.activeScope && root.scopeKey === scope && !root.normalRoleCompetingOverlay)
                    root.normalRoleRecognitionRequested(scope, cycle)
                else studio.discardNormalRoleUi(cycle)
            }
            onSubmitted: (scope, goal) => {
                if (!root.scopeReady || root.scopeKey !== scope || (readOnlyIntentLoader.item.disclosure.normal === true ?
                    draft.text.trim() : draft.text) !== goal) return
                root.restoringDraft = true
                draft.clear()
                root.restoringDraft = false
                root.refreshMessages()
                conversation.showLatest()
            }
            onDismissed: scope => {
                if (!root.pendingNormalReviewJob && root.scopeReady && root.scopeKey === scope &&
                    (studio.normalRoleUiEnabled !== true || !root.normalRoleCompetingOverlay)) draft.forceActiveFocus(Qt.PopupFocusReason)
            }
            onSettled: Qt.callLater(root.openPendingNormalReview)
        }
    }
    Connections {
        target: studio
        enabled: root.projectChat && root.activeScope && studio.normalDraftIntentEnabled
        function onNormalDraftIntentReviewReady(job) {
            if (root.selectedPlanModalOpen || !root.scopeReady || !root.activeScope || !readOnlyIntentLoader.item ||
                    (studio.normalRoleUiEnabled === true && (!root.visible || root.normalRoleCompetingOverlay)) ||
                    (root.pendingNormalReviewJob && root.pendingNormalReviewJob !== job)) {
                studio.discardNormalDraftIntentReview(job)
                return
            }
            root.pendingNormalReviewJob = job
            root.pendingNormalReviewScope = root.scopeKey
            root.openPendingNormalReview()
        }
    }
    function sendDraft() {
        if (draft.inputMethodComposing || selectedPlanModalOpen || submitting || !scopeReady) return
        if (projectChat && (normalChatMenus.engaged || pendingNormalReviewJob)) return
        if (canOpenSelectedPlan && canSuggestBatch && typeof studio.selectedPlanDraftHint === "function") {
            const key = studio.selectedPlanDraftHint(scopeKey, draft.text)
            if (key) {
                batchChoice.present(scopeKey, draft.text, key)
                return
            }
        }
        submitMessage(draft.text, true)
    }

    // Pressing Return on an eligible empty project cannot silently send
    // evidence, schedule a job or choose the older planner. Always retain
    // the ordinary explicit Send path. Dismissal does nothing to the draft.
    AntDialog {
        id: batchChoice
        objectName: "selectedPlanSendChoice"
        anchors.centerIn: Overlay.overlay
        title: "使用已识别的这批素材？"
        modal: true
        closePolicy: Popup.CloseOnEscape
        standardButtons: Dialog.NoButton
        width: Math.max(0, Math.min(Theme.consentDialogMaximumWidth, Overlay.overlay.width - 32))
        height: Math.max(0, Math.min(Theme.consentDialogCompactHeight, Overlay.overlay.height - 32))
        property var ticket: null
        property string route: ""
        readonly property bool current: ticket !== null && root.canSuggestBatch &&
            ticket.project === root.scopeKey && ticket.goal === draft.text &&
            ticket.project === studio.projectId && ticket.revision === studio.project.revision
        function present(project, goal, key) {
            if (ticket || visible || !root.canOpenSelectedPlan || !root.canSuggestBatch || !key ||
                    project !== root.scopeKey || goal !== draft.text) return
            route = ""
            ticket = { project, goal, key, revision: studio.project.revision }
            if (!current) { ticket = null; return }
            open()
        }
        function revoke() {
            route = ""
            if (visible) reject()
        }
        function choose(value) {
            if (!opened || route || !current) return
            // A close without this deliberate action never picks a path.
            route = value
            close()
        }
        onOpened: cancelChoice.forceActiveFocus(Qt.PopupFocusReason)
        onCurrentChanged: if (!current && ticket) revoke()
        onRejected: route = ""
        onClosed: {
            const context = ticket
            const choice = current ? route : ""
            route = ""
            ticket = null
            if (!context || !root.canOpenSelectedPlan || !root.canSuggestBatch || root.scopeKey !== context.project ||
                    draft.text !== context.goal) return
            if (choice && studio.selectedPlanDraftHint(context.project, context.goal) === context.key) {
                if (choice === "review") root.requestSelectedPlan()
                if (choice === "ordinary") root.submitMessage(context.goal, true)
            } else if (root.selectedPlanOwnerAvailable) {
                draft.forceActiveFocus(Qt.PopupFocusReason)
            }
        }
        Connections {
            target: studio
            ignoreUnknownSignals: true
            function onProjectChanged() { if (batchChoice.ticket) batchChoice.revoke() }
            function onSettingsChanged() { if (batchChoice.ticket) batchChoice.revoke() }
        }
        ColumnLayout {
            anchors.fill: parent
            spacing: 8
            AntReadOnlyText {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                Layout.fillHeight: true
                Layout.minimumHeight: 0
                text: batchChoice.ticket?.goal || ""
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                ActionButton {
                    id: cancelChoice
                    text: "取消"
                    onClicked: batchChoice.reject()
                }
                Item { Layout.fillWidth: true; Layout.minimumWidth: 0 }
                ActionButton {
                    objectName: "selectedPlanNormalSend"
                    text: "普通发送"
                    enabled: batchChoice.current && batchChoice.opened && !batchChoice.route
                    onClicked: batchChoice.choose("ordinary")
                }
                ActionButton {
                    objectName: "selectedPlanReviewBatch"
                    text: "核对本批"
                    primary: true
                    enabled: batchChoice.current && batchChoice.opened && !batchChoice.route
                    onClicked: batchChoice.choose("review")
                }
            }
        }
    }
    function receive(drop) {
        if (selectedPlanModalOpen) return
        if (drop.hasUrls)
            studio.attachUrls(drop.urls)
        else if (!root.projectChat && drop.source?.referenceItems?.length)
            studio.attachLibraryItems(drop.source.referenceItems)
        else if (drop.source && drop.source.referenceKind === "project")
            studio.attachProject(drop.source.referenceId)
        else if (drop.source && drop.source.referenceKind === "folder")
            studio.attachFolder(drop.source.referenceId)
        else
            return
        drop.acceptProposedAction()
    }
    component MessageBubble: Column {
        id: row
        required property var message
        required property real progressValue
        readonly property bool fromUser: message.role === "user"
        readonly property var attachments: message.attachments || []
        readonly property var execution: message.execution || ({})
        readonly property var titleSuggestion: message.titleSuggestion || ({})
        readonly property bool hasExecution: !fromUser && (execution.steps || []).length > 0
        readonly property bool live: progressValue >= 0
        readonly property bool expanded: root.expandedMessages[message.id] ?? (row.live && (execution.steps || []).length <= 6)
        readonly property int elapsed: message.planning && message.createdAt ? Math.max(0,
            Math.floor((root.currentClock - Date.parse(message.createdAt)) / 1000)) : 0
        readonly property string styleName: root.projectChat && fromUser && (message.text === root.styleStarterPrompt || !!message.filmJob)
            ? (root.host.styleSnapshot.find(style => style.id === message.styleId)?.name || "") : ""
        readonly property string statusText: message.status === "error" && root.retryFilmCheck &&
            root.latestProjectJob.messageId === message.id && root.latestProjectJob.savedTimelineEdit
            ? "已保存，检查未通过" : ({
            "queued": "等待中", "pending": "待处理", "steering": "正在引导",
            "received": "已接收", "running": "处理中", "error": "执行失败", "stopped": "已停止"
        })[message.status] || ""
        spacing: 6

        Row {
            x: 2
            spacing: 7
            width: parent.width - 4
            Rectangle {
                width: 5
                height: 5
                radius: width / 2
                anchors.verticalCenter: parent.verticalCenter
                color: row.fromUser ? Theme.focus : Theme.secondary
            }
            LabelText {
                text: row.fromUser ? "你" : (root.projectChat ? "剪辑助手" : "项目助手")
                font.pixelSize: 11
                font.weight: Font.DemiBold
                color: Theme.secondary
            }
        }
        Rectangle {
            id: bubble
            objectName: "chatBubble-" + row.message.id
            width: row.width
            height: contents.implicitHeight + 22
            radius: 9
            color: row.fromUser ? Theme.selected : Theme.inset
            border.color: Theme.line

            Column {
                id: contents
                x: 12
                y: 11
                width: parent.width - 24
                spacing: 8
                TextEdit {
                    id: body
                    objectName: "chatMessageText"
                    width: parent.width
                    readOnly: true
                    selectByMouse: true
                    font.features: Theme.numericFontFeatures
                    text: row.styleName ? row.message.text + "\n风格 · " + row.styleName : (row.message.text || "")
                    wrapMode: TextEdit.Wrap
                    font.pixelSize: 14
                    color: Theme.text
                    textFormat: TextEdit.PlainText
                    TextActions {
                        target: body
                        pointerArea: bubble
                        copyWhole: true
                        popupOwner: root.projectChat ? normalChatMenus : null
                    }
                }
                Flow {
                    id: attachmentChips
                    visible: row.attachments.length > 0
                    width: parent.width
                    spacing: 4
                    Repeater {
                        model: row.attachments
                        Rectangle {
                            required property var modelData
                            required property int index
                            objectName: "chatAttachment-" + index
                            width: Math.min(attachmentChips.width, chipLabel.implicitWidth + 14)
                            height: 22
                            radius: 5
                            color: Theme.control
                            border.color: Theme.line
                            LabelText {
                                id: chipLabel
                                objectName: "chatAttachmentLabel"
                                anchors.fill: parent
                                anchors.leftMargin: 7
                                anchors.rightMargin: 7
                                text: root.attachmentLabel(parent.modelData)
                                textFormat: Text.PlainText
                                font.pixelSize: 11
                                color: Theme.secondary
                            }
                            HoverHandler { id: chipHover }
                            ToolTip.visible: chipHover.hovered && chipLabel.truncated
                            ToolTip.text: chipLabel.text
                        }
                    }
                }
                RowLayout {
                    visible: row.titleSuggestion.state === "pending"
                    width: parent.width
                    ActionButton {
                        objectName: "adoptProjectTitle-" + row.message.id
                        text: "使用建议名称"
                        enabled: !studio.busy
                        onClicked: studio.resolveProjectTitle(row.message.id, true)
                    }
                    ActionButton {
                        text: "保留原名"
                        plain: true
                        onClicked: studio.resolveProjectTitle(row.message.id, false)
                    }
                }
                LabelText {
                    readonly property string result: ({
                        adopted: "已采用", kept: "已保留原名", expired: "项目已更新，建议已失效"
                    })[row.titleSuggestion.state] || ""
                    width: parent.width
                    visible: !!result
                    text: result
                    color: Theme.secondary
                    font.pixelSize: 11
                }
                AntProgressBar {
                    visible: row.live
                    width: parent.width
                    value: Math.max(0, row.progressValue)
                    indeterminate: !!row.message.planning
                    implicitHeight: 4
                }
                LabelText {
                    visible: !!row.message.planning && row.elapsed >= 5
                    width: parent.width
                    text: row.elapsed >= 60
                        ? "已用时 " + Math.floor(row.elapsed / 60) + " 分 " + row.elapsed % 60 + " 秒"
                        : "已用时 " + row.elapsed + " 秒"
                    color: Theme.secondary
                    font.pixelSize: 10
                }
                ActionButton {
                    id: disclosure
                    objectName: "chatDetails-" + row.message.id
                    visible: row.hasExecution
                    width: Math.min(parent.width, implicitWidth)
                    implicitWidth: 108
                    implicitHeight: Theme.controlSm
                    plain: true
                    checkable: true
                    checked: row.expanded
                    text: "思路与操作"
                    Accessible.description: checked ? "已展开" : "已折叠"
                    onToggled: root.setExpanded(row.message.id, checked)
                    contentItem: Item {
                        Row {
                            anchors.left: parent.left
                            anchors.leftMargin: 4
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: 5
                            ThemedIcon {
                                anchors.verticalCenter: parent.verticalCenter
                                source: "icons/homeRight.svg"
                                width: 10
                                height: 10
                                rotation: disclosure.checked ? 90 : 0
                                Behavior on rotation {
                                    enabled: !Theme.reduceMotion
                                    NumberAnimation { duration: 120; easing.type: Easing.OutCubic }
                                }
                            }
                            LabelText { text: disclosure.text; color: Theme.secondary; font.pixelSize: 11 }
                        }
                    }
                }
                Item {
                    id: details
                    property real reveal: row.hasExecution && row.expanded ? 1 : 0
                    Behavior on reveal {
                        enabled: !Theme.reduceMotion && root.historyReady
                        DisclosureMotion {}
                    }
                    width: parent.width
                    height: Math.round(detailLoader.implicitHeight * reveal)
                    visible: detailLoader.active
                    clip: reveal < 1
                    Loader {
                        id: detailLoader
                        width: parent.width
                        active: row.hasExecution && (row.expanded || details.reveal > 0)
                        sourceComponent: Column {
                            objectName: "chatExecution-" + row.message.id
                            spacing: 6
                            Rectangle { width: parent.width; height: 1; color: Theme.line }
                            LabelText {
                                width: parent.width
                                visible: !!text
                                text: row.execution.plan || ""
                                textFormat: Text.PlainText
                                color: Theme.secondary
                                wrapMode: Text.Wrap
                                font.pixelSize: 11
                            }
                            Repeater {
                                model: row.execution.steps || []
                                RowLayout {
                                    required property var modelData
                                    width: parent.width
                                    spacing: 8
                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        spacing: 2
                                        LabelText {
                                            Layout.fillWidth: true
                                            text: modelData.label + (modelData.count > 1 ? " × " + modelData.count : "")
                                            textFormat: Text.PlainText
                                            wrapMode: Text.Wrap
                                            font.pixelSize: 11
                                        }
                                        LabelText {
                                            Layout.fillWidth: true
                                            visible: !!modelData.detail
                                            text: modelData.detail || ""
                                            textFormat: Text.PlainText
                                            wrapMode: Text.Wrap
                                            font.pixelSize: 11
                                            color: Theme.secondary
                                        }
                                    }
                                    LabelText {
                                        text: ({
                                            "pending": "待执行", "running": "进行中", "completed": "已处理",
                                            "failed": "未完成", "paused": "已暂停", "cancelled": "已停止",
                                            "queued": "等待中"
                                        })[modelData.status] || ""
                                        color: modelData.status === "failed" ? Theme.danger
                                            : modelData.status === "running" ? Theme.accent : Theme.secondary
                                        font.pixelSize: 10
                                    }
                                }
                            }
                            LabelText {
                                visible: row.execution.omitted > 0
                                text: visible ? "另有 " + row.execution.omitted + " 项操作" : ""
                                color: Theme.muted
                                font.pixelSize: 10
                            }
                        }
                    }
                }
            }
        }
        Row {
            x: 3
            spacing: 5
            visible: row.statusText.length > 0
            LabelText {
                objectName: "chatMessageStatus-" + row.message.id
                text: row.statusText
                color: row.message.status === "error" ? Theme.danger : Theme.secondary
                font.pixelSize: 11
            }
            ActionButton {
                visible: root.projectChat && row.message.status === "queued"
                text: "立即引导"
                onClicked: studio.steer(row.message.id)
            }
        }
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 10
        spacing: 6
        RowLayout {
            Layout.fillWidth: true
            spacing: 4
            ThemedIcon {
                id: assistantIcon
                source: root.projectChat ? "icons/editAssist.svg" : "icons/home12.svg"
                sourceSize.width: 18
                sourceSize.height: 18
            }
            LabelText {
                text: root.projectChat ? "剪辑助手" : "项目助手"
                font.weight: Font.DemiBold
                Layout.fillWidth: true
            }
            ActionButton {
                objectName: root.projectChat ? "editorModelSettings" : "assistantModelSettings"
                text: root.compact ? "" : "模型设置"
                hint: "模型设置"
                glyph: "editTune"
                plain: true
                onClicked: root.host.showManager("模型连接")
            }
            ActionButton {
                visible: root.projectChat
                glyph: "home6"
                plain: true
                hint: "用量统计"
                onClicked: root.host.showManager("用量统计")
            }
            ActionButton {
                visible: root.projectChat
                glyph: "editClock"
                plain: true
                hint: "编辑历史"
                onClicked: root.host.showManager("编辑历史")
            }
        }
        Rectangle {
            id: taskPlan
            objectName: "filmTaskPlan"
            Layout.fillWidth: true
            visible: !!root.film.id
            // Job progress changes frequently. Keep the model and scroll position
            // stable until the actual step labels change.
            readonly property string stepKey: JSON.stringify(root.film.steps || [])
            readonly property var steps: JSON.parse(stepKey)
            readonly property real listHeight: Math.min(steps.length * Theme.controlSm, root.height * .24)
            property real reveal: root.checklistOpen && !!root.film.id ? 1 : 0
            Behavior on reveal {
                enabled: !Theme.reduceMotion && taskPlan.visible
                DisclosureMotion {}
            }
            Layout.preferredHeight: progressHeader.height + Math.round(listHeight * reveal)
            clip: true
            color: Theme.inset
            radius: Theme.controlRadius
            ActionButton {
                id: progressHeader
                objectName: "filmProgressHeader"
                width: parent.width
                rightPadding: 16
                plain: true
                text: root.film.id ? "需求清单  ·  " + (root.film.paused ? "已暂停" : (taskPlan.steps[root.film.done] || "处理中")) : ""
                hint: root.film.phase || ""
                Accessible.description: root.checklistOpen ? "已展开" : "已折叠"
                onClicked: root.checklistOpen = !root.checklistOpen
                ThemedIcon {
                    source: "icons/homeRight.svg"
                    anchors.right: parent.right
                    anchors.rightMargin: 6
                    anchors.verticalCenter: parent.verticalCenter
                    width: 10
                    height: 10
                    rotation: 90 * taskPlan.reveal
                }
            }
            ListView {
                id: taskSteps
                objectName: "filmTaskSteps"
                y: progressHeader.height
                height: taskPlan.listHeight
                visible: taskPlan.reveal > 0
                enabled: root.checklistOpen
                width: parent.width
                clip: true
                model: taskPlan.steps
                ScrollBar.vertical: ScrollBar {}
                delegate: LabelText {
                    required property int index
                    required property string modelData
                    width: taskSteps.width
                    leftPadding: 12
                    height: Theme.controlSm
                    text: (index < root.film.done ? "✓  " : (index + 1) + "   ") + modelData
                    color: index === root.film.done ? Theme.accent : Theme.secondary
                }
            }
        }
        Rectangle {
            objectName: "homeTaskPlan"
            visible: root.plans.length > 0
            Layout.fillWidth: true
            Layout.preferredHeight: planBox.implicitHeight + 12
            color: Theme.inset
            radius: 7
            border.color: Theme.line
            ColumnLayout {
                id: planBox
                anchors.fill: parent
                anchors.margins: 6
                spacing: 3
                ActionButton {
                    Layout.fillWidth: true
                    plain: true
                    glyph: "homeList"
                    text: "任务计划 · " + root.plans.length + " 组 " + (root.plansExpanded ? "⌃" : "⌄")
                    onClicked: root.plansExpanded = !root.plansExpanded
                }
                Flickable {
                    id: planScroll
                    property real reveal: root.plansExpanded ? 1 : 0
                    Behavior on reveal {
                        enabled: !Theme.reduceMotion && planScroll.parent.visible
                        DisclosureMotion {}
                    }
                    visible: reveal > 0
                    enabled: root.plansExpanded
                    Layout.fillWidth: true
                    Layout.preferredHeight: Math.round(reveal * Math.min(138, planRows.implicitHeight))
                    contentWidth: width
                    contentHeight: planRows.implicitHeight
                    clip: true
                    ScrollBar.vertical: ScrollBar {}
                    Column {
                        id: planRows
                        width: planScroll.width - 10
                        spacing: 8
                        Repeater {
                            model: root.plans
                            Column {
                                required property var modelData
                                width: planRows.width
                                spacing: 4
                                LabelText {
                                    width: parent.width
                                    font.weight: Font.DemiBold
                                    font.pixelSize: 11
                                    text: parent.modelData.title
                                }
                                LabelText {
                                    visible: text.length > 0
                                    width: parent.width
                                    text: parent.modelData.summary
                                    color: Theme.secondary
                                    font.pixelSize: 11
                                }
                                LabelText {
                                    visible: !parent.modelData.steps.length
                                    text: "等候安排"
                                    color: Theme.secondary
                                    font.pixelSize: 11
                                }
                                Repeater {
                                    model: parent.modelData.steps
                                    RowLayout {
                                        required property var modelData
                                        width: parent.width
                                        ThemedIcon {
                                            source: "icons/" + (parent.modelData.status === "completed" ? "editCheckCircle" : "homeClock") + ".svg"
                                            Layout.preferredWidth: 12
                                            Layout.preferredHeight: 12
                                        }
                                        LabelText {
                                            Layout.fillWidth: true
                                            text: parent.modelData.name
                                            font.pixelSize: 11
                                        }
                                        LabelText {
                                            Layout.maximumWidth: parent.width * .51
                                            text: (parent.modelData.phase || "等待安排") +
                                                (parent.modelData.status === "running" && parent.modelData.progress > 0
                                                ? " " + Math.round(100 * parent.modelData.progress) + "%" : "")
                                            color: parent.modelData.status === "failed" ? Theme.danger : Theme.secondary
                                            font.pixelSize: 11
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
        ListView {
            id: conversation
            objectName: root.activeScope ? "assistantConversation" : ""
            opacity: root.historyReady ? 1 : 0
            enabled: root.historyReady
            Layout.fillWidth: true
            Layout.fillHeight: true
            boundsBehavior: Flickable.DragAndOvershootBounds
            clip: true
            spacing: 17
            cacheBuffer: 220
            model: messageRows
            property bool followingLatest: true

            function positionAtLatest() {
                if (!followingLatest || dragging || flicking || chatScrollbar.pressed)
                    return
                forceLayout()
                positionViewAtEnd()
            }
            function showLatest() {
                followingLatest = true
                Qt.callLater(positionAtLatest)
            }
            function loadEarlier() {
                const previousCount = root.historyCount
                followingLatest = false
                root.historyLimit += root.historyPageSize
                root.historyDirty = true
                root.refreshMessages()
                forceLayout()
                positionViewAtIndex(root.historyCount - previousCount, ListView.Beginning)
            }
            onHeightChanged: if (followingLatest) Qt.callLater(positionAtLatest)
            onContentHeightChanged: if (followingLatest) Qt.callLater(positionAtLatest)
            onCountChanged: if (followingLatest) Qt.callLater(positionAtLatest)
            onMovementStarted: followingLatest = false
            onMovementEnded: if (atYEnd) followingLatest = true
            ScrollBar.vertical: ScrollBar {
                id: chatScrollbar
                onPressedChanged: conversation.followingLatest = !pressed && conversation.atYEnd
            }

            header: Column {
                width: conversation.width
                bottomPadding: root.showStyleStarter || earlier.visible ? 12 : 0
                Column {
                    visible: root.showStyleStarter
                    width: parent.width
                    spacing: 5
                    ActionButton {
                        objectName: root.projectChat ? "assistantSmartStarter" : ""
                        anchors.horizontalCenter: parent.horizontalCenter
                        width: Math.min(root.columnWidth, implicitWidth)
                        text: "AI 智能剪辑"
                        primary: true
                        enabled: root.hasStarterVideo && !studio.busy
                        onClicked: filmDialog.choose("auto")
                    }
                    ActionButton {
                        id: styleStarter
                        objectName: root.projectChat ? "assistantStyleStarter" : ""
                        anchors.horizontalCenter: parent.horizontalCenter
                        width: Math.min(root.columnWidth, implicitWidth)
                        text: "使用别人的风格剪辑"
                        enabled: root.hasStarterVideo && !studio.busy
                        onClicked: filmDialog.choose("style")
                    }
                    LabelText {
                        visible: !styleStarter.enabled
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: "先导入视频或图片"
                        color: Theme.secondary
                        font.pixelSize: 11
                    }
                }
                ActionButton {
                    id: earlier
                    objectName: root.activeScope ? "loadEarlierChatMessages" : ""
                    visible: root.hasEarlier
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: "查看更早消息"
                    plain: true
                    onClicked: conversation.loadEarlier()
                }
            }
            delegate: Item {
                id: messageItem
                required property string payload
                required property real progressValue
                width: ListView.view.width
                height: bubbleContent.implicitHeight + 8
                MessageBubble {
                    id: bubbleContent
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: root.columnWidth
                    message: JSON.parse(messageItem.payload)
                    progressValue: messageItem.progressValue
                }
            }
            footer: Column {
                width: conversation.width
                spacing: 8
                topPadding: root.proposals.length ? 8 : 0
                bottomPadding: messageRows.count && !root.proposals.length ? 46 : 8
                Repeater {
                    model: proposalRows
                    PendingProposalCard {
                        required property string payload
                        anchors.horizontalCenter: parent.horizontalCenter
                        width: root.columnWidth
                        proposal: JSON.parse(payload)
                        currentProject: root.activeScope && root.projectChat && proposal.projectId === root.scopeKey
                        canRequestApply: !root.proposalBackend.busy
                        onPreviewRequested: (id, sourceControl) => root.proposalPreviewRequested(id, sourceControl)
                        onApplyRequested: id => root.requestProposalApply(id)
                        onDiscardRequested: id => root.requestProposalDiscard(id)
                    }
                }
            }
        }
        Flickable {
            visible: studio.attachments.length > 0
            Layout.fillWidth: true
            Layout.preferredHeight: 28
            contentWidth: chips.width
            clip: true
            Row {
                id: chips
                spacing: 4
                Repeater {
                    model: studio.attachments
                    ActionButton {
                        id: chip
                        required property var modelData
                        required property int index
                        objectName: root.projectChat && studio.normalRoleUiEnabled === true ? "assistantAttachmentRole-" + index : ""
                        text: root.attachmentLabel(modelData)
                        hint: "选择附件用途或移除"
                        onClicked: roleMenu.popup()
                        AntMenu {
                            id: roleMenu
                            objectName: root.projectChat && studio.normalRoleUiEnabled === true ? "assistantAttachmentRoleMenu-" + chip.index : ""
                            normalRolePopupOwner: normalChatMenus
                            Repeater {
                                model: root.attachmentRoles
                                AntMenuItem {
                                    required property var modelData
                                    text: modelData[1]
                                    checkable: true
                                    checked: (chip.modelData.role || "auto") === modelData[0]
                                    onTriggered: studio.setAttachmentRole(chip.modelData.id, modelData[0])
                                }
                            }
                            MenuSeparator {}
                            AntMenuItem {
                                text: "移除附件"
                                onTriggered: studio.removeAttachment(chip.modelData.id)
                            }
                        }
                    }
                }
            }
        }
        TailTrim {
            id: tailReview
            objectName: root.projectChat ? "chatTailTrim" : ""
            property string goal: ""
            chat: true
            durationMs: 0
            visible: !!proposal && root.projectChat && root.activeScope
            enabled: !draft.inputMethodComposing && !root.selectedPlanBlockedByEditor &&
                     !root.ordinaryDraftModalOpen && root.scopeReady && !studio.busy
            Layout.alignment: Qt.AlignHCenter
            Layout.preferredWidth: root.columnWidth
            Layout.minimumWidth: 0
            onApplied: {
                if (root.scopeReady && draft.text === goal && studio.draft() === "") draft.clear()
                root.refreshMessages()
                conversation.showLatest()
            }
        }
        Rectangle {
            Layout.alignment: Qt.AlignHCenter
            Layout.preferredWidth: root.columnWidth
            Layout.preferredHeight: composer.implicitHeight + 14
            radius: 10
            color: Theme.control
            border.color: draft.activeFocus ? Theme.focus : Theme.strongLine
            ColumnLayout {
                id: composer
                enabled: !root.selectedPlanModalOpen
                anchors.fill: parent
                anchors.margins: 7
                spacing: 4
                AntTextScroll {
                    id: draftScroll
                    objectName: root.activeScope ? "assistantDraftScroll" : ""
                    editor: draft
                    minimumEditorHeight: 38
                    maximumEditorHeight: Math.max(64, Math.min(root.compact ? Theme.draftCompactMaximum : Theme.draftMaximum,
                            root.height * (root.compact ? .27 : .30)))
                    Layout.fillWidth: true
                    Layout.preferredHeight: implicitHeight
                    AntTextArea {
                        id: draft
                        popupOwner: root.projectChat ? normalChatMenus : null
                        objectName: root.activeScope ? "assistantDraft" : ""
                        opacity: root.scopeReady ? 1 : 0
                        // Disable interaction during the scope swap without
                        // rebuilding TextActions' native editable menu entries.
                        enabled: root.scopeReady
                        onTextChanged: {
                            if (tailReview?.proposal) tailReview.reset()
                            root.mentionDismissed = false
                            styleSuggestions.choice = 0
                            if (root.scopeReady && !root.restoringDraft) studio.setDraft(text)
                        }
                        rightPadding: 15
                        wrapMode: TextEdit.Wrap
                        verticalAlignment: TextEdit.AlignTop
                        color: Theme.text
                        placeholderTextColor: Theme.muted
                        placeholderText: root.projectChat ? "描述你的剪辑需求…" : "拖入素材或项目，输入要求。用 @ 提及风格。"
                        font.pixelSize: 14
                        background: null
                        selectByMouse: true
                        function submit(event) {
                            if (inputMethodComposing) {
                                // The native IME receives its keyboard event first. If
                                // a composing key still reaches the editor, do not
                                // submit or insert an accidental draft newline.
                                event.accepted = true
                                return
                            }
                            if (!(event.modifiers & Qt.ShiftModifier)) {
                                if (styleSuggestions.visible)
                                    root.insertStyle(root.matchingStyles[styleSuggestions.choice])
                                else root.sendDraft()
                                event.accepted = true
                            } else
                                event.accepted = false
                        }
                        Keys.onReturnPressed: event => submit(event)
                        Keys.onEnterPressed: event => submit(event)
                        Keys.onPressed: event => {
                            if (inputMethodComposing) {
                                if (event.key === Qt.Key_Escape) event.accepted = true
                                return
                            }
                            if (!styleSuggestions.visible) return
                            if (event.key === Qt.Key_Down || event.key === Qt.Key_Up) {
                                const count = root.matchingStyles.length
                                styleSuggestions.choice = (styleSuggestions.choice + count +
                                    (event.key === Qt.Key_Down ? 1 : -1)) % count
                            } else if (event.key === Qt.Key_Tab) {
                                root.insertStyle(root.matchingStyles[styleSuggestions.choice])
                            } else if (event.key === Qt.Key_Escape) {
                                root.mentionDismissed = true
                            } else return
                            event.accepted = true
                        }
                        Popup {
                            id: styleSuggestions
                            PopupEnter { target: styleSuggestions }
                            NormalRolePopupFence {
                                target: styleSuggestions
                                popupScope: normalChatMenus
                            }
                            objectName: root.activeScope ? "assistantStyleMentions" : ""
                            parent: draftScroll
                            y: -height - 4
                            width: Math.min(240, draft.width)
                            padding: 4
                            property int choice: 0
                            visible: draft.activeFocus && root.matchingStyles.length > 0
                            closePolicy: Popup.NoAutoClose
                            background: Rectangle { color: Theme.raised; border.color: Theme.strongLine; radius: 7 }
                            contentItem: Column {
                                Repeater {
                                    model: root.matchingStyles
                                    ActionButton {
                                        required property var modelData
                                        required property int index
                                        width: parent.width
                                        active: styleSuggestions.choice === index
                                        plain: true
                                        text: modelData.name
                                        onClicked: root.insertStyle(modelData)
                                    }
                                }
                            }
                        }
                    }
                }
                RowLayout {
                    visible: root.ordinaryDraftEntryVisible
                    Layout.fillWidth: true
                    spacing: 4
                    LabelText {
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        text: root.ordinaryAllScopeAvailable ? "全部已导入视频" : ""
                        color: Theme.secondary
                        font.pixelSize: 12
                    }
                    ActionButton {
                        objectName: root.activeScope ? "ordinaryWholeDraftOpen" : ""
                        text: root.ordinaryAllScopeAvailable ? "生成草稿" : "取消素材选择后生成"
                        enabled: root.scopeReady && root.ordinaryAllScopeAvailable && !root.submitting && !studio.busy &&
                            !root.pausedJob.id && !root.hasQueuedMessages && !studio.attachments.length &&
                            !draft.inputMethodComposing && draft.text.trim().length > 0
                        onClicked: root.requestOrdinaryDraft()
                    }
                }
                RowLayout {
                    visible: root.readOnlyIntentEntryVisible
                    Layout.fillWidth: true
                    Item { Layout.fillWidth: true }
                    ActionButton {
                        objectName: root.activeScope ? "readOnlyIntentProposalOpen" : ""
                        text: "规划素材"
                        enabled: root.scopeReady && !root.submitting && !studio.busy &&
                            !root.pausedJob.id && !root.hasQueuedMessages && !studio.attachments.length &&
                            !draft.inputMethodComposing && draft.text.trim().length > 0
                        onClicked: root.requestReadOnlyIntent()
                    }
                }
                ActionButton {
                    objectName: "selectedPlanOpen"
                    visible: root.selectedPlanEntryVisible || root.selectedPlanModalOpen
                    enabled: root.canOpenSelectedPlan
                    Layout.alignment: Qt.AlignRight
                    text: "编排本批"
                    onClicked: root.requestSelectedPlan()
                }
                RowLayout {
                    visible: studio.busy || !!root.pausedJob.id || root.hasQueuedMessages || root.queuePaused || root.canRetryJob
                    Layout.fillWidth: true
                    spacing: 4
                    Item { Layout.fillWidth: true }
                    ActionButton {
                        objectName: root.activeScope ? "chatInterrupt" : ""
                        visible: studio.busy
                        text: root.projectChat ? "中断" : "停止"
                        implicitHeight: Theme.controlSm
                        onClicked: {
                            const editing = root.projectChat && studio.activeJobsView.some(job =>
                                job.projectId === root.scopeKey && job.status === "running")
                            if (editing) root.stopRequested()
                            else studio.stopTask()
                        }
                    }
                    ActionButton {
                        visible: root.canRetryJob
                        objectName: visible ? "retryChatJob-" + root.latestProjectJob.messageId : ""
                        text: root.retryFilmCheck ? "重新检查" : "重试"
                        hint: root.retryFilmCheck ? "只检查已保存的时间线，不重新剪辑或导出" : ""
                        implicitHeight: Theme.controlSm
                        onClicked: if (root.canRetryJob) studio.retryJob(root.latestProjectJob.id)
                    }
                    ActionButton {
                        visible: !studio.busy && !!root.pausedJob.id
                        text: "继续"
                        implicitHeight: Theme.controlSm
                        onClicked: root.pausedJob.filmVersion === 1 ? studio.resumeQueue() : studio.retryJob(root.pausedJob.id)
                    }
                    ActionButton {
                        visible: !studio.busy && !root.pausedJob.id && (root.hasQueuedMessages || root.queuePaused)
                        enabled: root.historyReady
                        text: "继续队列"
                        implicitHeight: Theme.controlSm
                        onClicked: { if (root.historyReady) studio.resumeQueue() }
                    }
                }
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 4
                    ActionButton {
                        glyph: "editPlus1"
                        objectName: root.projectChat && studio.normalRoleUiEnabled === true ? "assistantAttach" : ""
                        plain: true
                        implicitHeight: Theme.controlSm
                        hint: "添加附件"
                        onClicked: attachMenu.popup()
                        AntMenu {
                            id: attachMenu
                            objectName: root.projectChat && studio.normalRoleUiEnabled === true ? "assistantAttachMenu" : ""
                            normalRolePopupOwner: normalChatMenus
                            AntMenuItem {
                                visible: root.projectChat
                                height: visible ? implicitHeight : 0
                                text: "AI 智能剪辑"
                                enabled: !studio.busy
                                onTriggered: filmDialog.choose("auto")
                            }
                            AntMenuItem {
                                visible: root.projectChat
                                height: visible ? implicitHeight : 0
                                text: "使用别人的风格剪辑"
                                enabled: !studio.busy
                                onTriggered: filmDialog.choose("style")
                            }
                            AntMenuItem {
                                visible: root.projectChat
                                height: visible ? implicitHeight : 0
                                text: "内置技能"
                                enabled: !studio.busy
                                onTriggered: filmDialog.choose("skill")
                            }
                            AntMenuItem {
                                text: "添加本地文件"
                                onTriggered: root.host.pick(true)
                            }
                            AntMenuItem {
                                text: "添加源文件夹"
                                onTriggered: root.host.pickFolder()
                            }
                            AntMenuItem {
                                text: "已保存的素材目录"
                                onTriggered: root.host.showManager("素材目录")
                            }
                        }
                    }
                    ChatModels {
                        host: root.host
                        management: !root.projectChat
                        normalRolePopupOwner: normalChatMenus
                        Layout.minimumWidth: Theme.controlSm
                    }
                    Item {
                        Layout.fillWidth: true
                    }
                    ActionButton {
                        objectName: root.activeScope ? "assistantSend" : ""
                        glyph: root.projectChat && !studio.busy ? "editSend" : ""
                        hint: studio.busy ? "发送并排入队列" : "发送消息"
                        text: root.projectChat ? (studio.busy ? "排队" : "") : "发送"
                        primary: true
                        implicitHeight: Theme.controlSm
                        enabled: root.scopeReady && !root.submitting && !draft.inputMethodComposing && draft.text.trim().length > 0
                        onClicked: root.sendDraft()
                    }
                }
            }
        }
    }
    DropArea {
        anchors.fill: parent
        onDropped: drop => root.receive(drop)
        Rectangle {
            anchors.fill: parent
            color: "transparent"
            radius: 8
            border.color: Theme.focus
            border.width: 2
            visible: parent.containsDrag
        }
    }
}
