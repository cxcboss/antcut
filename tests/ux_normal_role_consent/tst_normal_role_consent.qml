import QtQuick
import QtTest
import "../../ui" as Ant

Item {
    Ant.Main { id: app; visible: true; width: 1370; height: 850 }
    TestCase {
        id: fixtureTest
        name: "NormalRoleConsentNativeUI"
        when: windowShown
        property var observedReview: null
        property var observedRecognition: null
        property string openedKind: ""
        property bool overlapAtRecognitionShow: false
        property int recognitionShowCount: 0
        property var events: []
        property bool verifiedDisplayedScope: false
        property bool genuineScopeScroll: false
        Connections {
            target: fixtureTest.observedReview
            function onOpened() {
                if (fixtureTest.observedReview.proposalState === "consent_required") fixtureTest.openedKind = "text"
                else if (fixtureTest.observedReview.proposalState === "review_required") fixtureTest.openedKind = "review"
                if (fixtureTest.openedKind) fixtureTest.events.push(fixtureTest.openedKind + "-opened")
            }
            function onAboutToHide() {
                if (fixtureTest.openedKind === "review") fixtureTest.events.push("review-about-to-hide")
            }
            function onClosed() {
                if (fixtureTest.openedKind) fixtureTest.events.push(fixtureTest.openedKind + "-closed")
                fixtureTest.openedKind = ""
            }
        }
        Connections {
            target: fixtureTest.observedRecognition
            function onAboutToShow() {
                ++fixtureTest.recognitionShowCount
                // The product handoff is inside the old native closed handler.
                // A later observer of that same signal may run after new aboutToShow.
                const oldPopup = fixtureTest.observedReview
                fixtureTest.overlapAtRecognitionShow = fixtureTest.overlapAtRecognitionShow ||
                    oldPopup.visible || oldPopup.cycleActive
                fixtureTest.events.push("recognition-about-to-show")
            }
            function onOpened() { fixtureTest.events.push("recognition-opened") }
            function onClosed() { fixtureTest.events.push("recognition-closed") }
        }
        function item(name, parent = app.contentItem) {
            const lookup = () => findChild(parent, name) || (parent === app.contentItem ? findChild(app, name) : null)
            tryVerify(() => !!lookup(), 8000, name)
            return lookup()
        }
        function click(name, parent) {
            const button = item(name, parent)
            tryVerify(() => button.visible && button.enabled, 8000, name + " must be visible and enabled")
            mouseClick(button)
        }
        function replayFreeBeforeChild() {
            const o = roleUiFixture.observation()
            compare(roleUiFixture.error(), "")
            compare(roleUiFixture.posts(), 1)
            compare(o.newJobs, 1)
            verify(!o.child && !o.queue && o.noNativeWrite && !o.exactReceipt)
            verify(o.documentUnchanged && o.headUnchanged && o.historyUnchanged && o.peerUnchanged && o.exportsEmpty)
        }
        function rejectAndObserveQuiet(modal, cycleProperty) {
            tryCompare(modal, "visible", false, 8000)
            tryCompare(modal, cycleProperty, false, 8000)
            tryVerify(() => roleUiFixture.observation().status === "cancelled", 15000)
            wait(1500) // after actual close and terminal cancellation; no automatic review/recognition re-entry
            replayFreeBeforeChild()
        }
        function namedVisualChildren(parent, prefix) {
            const matches = []
            function visit(node) {
                if (node.objectName && node.objectName.startsWith(prefix)) matches.push(node)
                for (const child of node.children) visit(child)
            }
            visit(parent)
            return matches
        }
        function itemFitsActualContainers(node, viewport) {
            // Check actual QQuickItem coordinates against every clipping
            // ancestor, the intended owner and the true app content viewport.
            if (!node.visible || node.width <= 0 || node.height <= 0 || node.opacity <= 0) return false
            const w = typeof node.contentWidth === "number" ? Math.min(node.width, node.contentWidth) : node.width
            const h = typeof node.contentHeight === "number" ? node.contentHeight : node.height
            if (!(w > 0 && h > 0) || h > node.height + 1 || node.truncated === true) return false
            let linked = false
            for (let p = node.parent; p; p = p.parent) {
                if (!p.visible || p.opacity <= 0) return false
                if (p === viewport) linked = true
                if (!p.clip && p !== viewport && p !== app.contentItem) continue
                const a = node.mapToItem(p, 0, 0), z = node.mapToItem(p, w, h)
                if (a.x < -1 || a.y < -1 || z.x > p.width + 1 || z.y > p.height + 1) return false
            }
            // Popup content may be reparented to the Qt overlay. Also verify
            // mapping into the actual application content rectangle.
            const a = node.mapToItem(app.contentItem, 0, 0), z = node.mapToItem(app.contentItem, w, h)
            return linked && a.x >= -1 && a.y >= -1 && z.x <= app.contentItem.width + 1 && z.y <= app.contentItem.height + 1
        }
        function revealThroughRealViewport(node, viewport) {
            for (let attempt = 0; attempt < 7 && !itemFitsActualContainers(node, viewport); ++attempt) {
                const loc = node.mapToItem(viewport, 0, 0), before = viewport.contentY
                verify(viewport.contentHeight > viewport.height && (loc.y < 0 || loc.y + node.height > viewport.height),
                    "displayed row clipped without a real vertical scroll route")
                // Real directed wheel event inside owner viewport; do not change
                // contentY, activeFocus, visibility, or popup state in the test.
                mouseWheel(viewport, viewport.width - 5, viewport.height / 2, 0, loc.y < 0 ? 120 : -120, Qt.NoButton, Qt.NoModifier)
                tryVerify(() => viewport.contentY !== before, 2000, "real owner wheel moves clipped viewport")
                genuineScopeScroll = true
            }
            verify(itemFitsActualContainers(node, viewport), "actual ready item readable within the clipped native viewport")
        }
        function assertPresentedRecognitionScope(popup) {
            const scope = item("normalRoleRecognitionScopeViewport", popup)
            const destination = item("normalRoleRecognitionDestination", popup)
            const recipient = item("readonlyValue", destination)
            const budget = item("normalRoleRecognitionBudget", popup)
            const disclosure = item("normalRoleRecognitionDisclosure", popup)
            verify(popup.visible && popup.opened && scope.visible && scope.clip && scope.width > 0 && scope.height > 0)
            verify(recipient.readOnly && recipient.selectByMouse)
            compare(recipient.text, "发送抽帧至 " + roleUiFixture.recipient() + " · image-model")
            compare(budget.text, "5 项 · 最多 1280 帧 / 1024 次请求")
            compare(disclosure.text, "不发送音轨或字幕文件\n抽帧可能含画面文字")
            for (const label of [recipient, budget, disclosure]) revealThroughRealViewport(label, scope)
            const names = roleUiFixture.fixtureSourceNames()
            compare(names.length, 5)
            const allRows = namedVisualChildren(scope, "normalRoleRecognitionSourceRow-")
            compare(allRows.length, 5)
            const pictureNames = []
            for (let i = 0; i < 5; ++i) {
                const actual = allRows.filter(row => row.objectName === "normalRoleRecognitionSourceRow-" + i)
                compare(actual.length, 1)
                const label = item("readonlyValue", actual[0])
                verify(label.readOnly && label.selectByMouse)
                if (i < 2) {
                    const prefix = (i + 1) + ". 画面："
                    verify(label.text.startsWith(prefix))
                    const basename = label.text.slice(prefix.length)
                    verify((basename === names[0] || basename === names[1]) && !pictureNames.includes(basename))
                    pictureNames.push(basename)
                } else {
                    const kinds = ["旁白", "配乐", "字幕"]
                    compare(label.text, (i + 1) + ". " + kinds[i - 2] + "：" + names[i])
                }
                revealThroughRealViewport(label, scope)
            }
            verifiedDisplayedScope = true
        }
        function test_twoSeparateRealConsents() {
            let reachedFinalChecks = false
            try {
                tryCompare(studio, "projectId", roleUiFixture.project(), 15000)
                verify(studio.normalDraftIntentEnabled && studio.normalRoleUiEnabled)
                verify(roleUiFixture.holdBaseline(), "empty actual timeline and exact owned Store baseline")
                const draft = item("assistantDraft")
                const sender = item("assistantSend")
                const review = item("readOnlyIntentProposalDialog")
                const recognition = item("sourceRecognitionDialog")
                observedReview = review
                observedRecognition = recognition
                // Seed only literal synthetic text. Focus and Send use genuine
                // widget events; no Submit/approval method invocation or fake
                // IME result. Actual IME handling is a distinct qualification.
                mouseClick(draft)
                tryCompare(draft, "activeFocus", true)
                draft.text = roleUiFixture.goal()
                tryCompare(sender, "enabled", true)
                compare(roleUiFixture.posts(), 0)
                keyClick(Qt.Key_Return)
                tryCompare(review, "proposalState", "consent_required", 8000)
                tryVerify(() => events.includes("text-opened"), 8000)
                compare(review.disclosure.projectedText, roleUiFixture.goal())
                compare(review.tokens.length, 5)
                compare(roleUiFixture.posts(), 0)
                verify(!recognition.visible && recognitionShowCount === 0)
                click("readOnlyIntentConfirm", review)
                // The real loopback server replies on its first timer turn.
                tryCompare(review, "proposalState", "review_required", 30000)
                tryVerify(() => events.includes("review-opened"), 8000)
                verify(events.indexOf("text-closed") >= 0 && events.indexOf("text-closed") < events.indexOf("review-opened"))
                verify(roleUiFixture.observeReviewOwner(), "one genuine readonly proposal owner at baseline delta")
                verify(review.review.requiresExplicitConfirmation)
                compare(item("readOnlyIntentConfirm", review).text, "只确认规划")
                verify(item("normalRoleCreate", review).visible && review.createReview.cycle)
                const rows = review.createReview.rows.join("\n")
                verify(rows.includes("时长") && rows.includes("画布") && rows.includes("编排模型"))
                verify(rows.includes("text-plan") && rows.includes(roleUiFixture.recipient()))
                verify(rows.includes("旁白") && rows.includes("100%") && rows.includes("配乐") && rows.includes("25%"))
                verify(rows.includes("原时码") && rows.includes("保留原声") && rows.includes("不导出"))
                replayFreeBeforeChild()
                if (roleUiFixture.mode() === "reject-create") {
                    events.push("review-reject-click")
                    click("readOnlyIntentDismiss", review)
                    rejectAndObserveQuiet(review, "cycleActive")
                    verify(recognitionShowCount === 0 && !recognition.visible && !recognition.popupCycleActive)
                    reachedFinalChecks = true
                    return
                }
                events.push("create-click")
                click("normalRoleCreate", review)
                tryVerify(() => events.includes("recognition-opened"), 15000)
                verify(!overlapAtRecognitionShow && recognitionShowCount === 1 && !review.visible && !review.cycleActive)
                verify(events.indexOf("create-click") < events.indexOf("review-about-to-hide"))
                verify(events.indexOf("review-about-to-hide") < events.indexOf("review-closed"))
                verify(events.indexOf("review-closed") < events.indexOf("recognition-opened"))
                verify(events.indexOf("recognition-about-to-show") < events.indexOf("recognition-opened"))
                tryVerify(() => recognition.normalView.state === "ready", 30000)
                assertPresentedRecognitionScope(recognition)
                replayFreeBeforeChild() // opening and readiness aren't approval
                if (roleUiFixture.mode() === "reject-recognition") {
                    events.push("recognition-reject-click")
                    click("normalRoleRecognitionDismiss", recognition)
                    rejectAndObserveQuiet(recognition, "popupCycleActive")
                    verify(events.includes("recognition-closed") && recognitionShowCount === 1)
                    reachedFinalChecks = true
                    return
                }
                events.push("recognition-approve-click")
                click("normalRoleRecognitionConfirm", recognition)
                tryVerify(() => roleUiFixture.error() ||
                    ["failed", "cancelled", "completed"].includes(roleUiFixture.observation().status), 180000)
                compare(roleUiFixture.error(), "")
                const result = roleUiFixture.observation()
                compare(result.status, "failed") // existing terminal class means unverified partial save, not Cancelled
                compare(result.stage, "role_composition_native_committed")
                verify(result.pendingAv && result.exactReceipt && result.exactSavedRows && result.oneAiRound && result.applied)
                verify(result.child && result.queue && result.recognized && !result.noNativeWrite)
                compare(result.newJobs, 2) // interpreter/planner owner + real recognition child, never an export job
                compare(result.revisionDelta, 1)
                compare(result.clipCount, 6) // two pictures, two independent audio clips, two authored cue clips
                verify(result.assetRowsUnchanged && result.peerUnchanged && result.exportsEmpty)
                tryVerify(() => events.includes("recognition-closed"), 15000)
                wait(1500)
                compare(roleUiFixture.posts(), 4)
                compare(recognitionShowCount, 1)
                verify(!review.visible && !recognition.visible && roleUiFixture.originalsUnchanged())
                reachedFinalChecks = true
            } finally {
                const recorded = roleUiFixture.record(events, reachedFinalChecks, verifiedDisplayedScope, genuineScopeScroll)
                observedReview = null
                observedRecognition = null
                if (reachedFinalChecks) verify(recorded, roleUiFixture.error())
            }
        }
    }
}
