import QtQuick
import QtTest
import "../../ui" as Ant

Item {
    Ant.Main { id: app; visible: true; width: 1370; height: 850 }
    TestCase {
        name: "OrdinaryWholeNativeUI"
        when: windowShown
        readonly property string goal: "剪个好看的短片"
        function item(name, parent = app.contentItem) {
            const lookup = () => findChild(parent, name) || (parent === app.contentItem ? findChild(app, name) : null)
            tryVerify(() => !!lookup(), 8000, name)
            return lookup()
        }
        function modal() { return item("ordinaryWholeDraftDialog") }
        function action() { return item("ordinaryWholeDraftOpen") }
        function draft() { return item("assistantDraft") }
        function snapshot(pid) { return JSON.stringify(ordinaryUiFixture.snapshot(pid)) }
        function capture(name) {
            if (ordinaryUiCaptureDirectory) {
                waitForPolish(app.contentItem)
                // Qt QuickTest's save() returns void. The actual runner
                // independently checks every required PNG, not this return.
                grabImage(app.contentItem).save(ordinaryUiCaptureDirectory + "/" + name + ".png")
            }
        }
        function assertNoEffect(pid, before, posts) {
            wait(250)
            compare(snapshot(pid), before)
            compare(ordinaryUiFixture.postCount(), posts)
        }
        function openDraft(text) {
            draft().text = text
            tryVerify(() => action().visible && action().enabled, 5000)
            mouseClick(action())
            tryCompare(modal(), "visible", true)
        }
        function dismiss() {
            const dialog = modal()
            mouseClick(item("ordinaryWholeDismiss", dialog))
            tryCompare(dialog, "visible", false)
        }
        function test_operatorFlow() {
            const eligible = ordinaryUiFixture.eligibleProject()
            const missing = ordinaryUiFixture.missingProject()
            tryCompare(studio, "projectId", eligible)
            tryVerify(() => !!item("assistantDraft") && !studio.busy)
            app.requestActivate()
            waitForPolish(app.contentItem)
            compare(typeof studio.prepareOrdinaryWholeSubmission, "undefined", "no raw-token API exposed to QML")
            compare(typeof studio.prepareOrdinaryWholeDraft, "undefined", "no qualification raw token exposed")
            if (!ordinaryUiFixture.enabledFixture()) {
                draft().text = goal
                compare(studio.ordinaryWholeSubmissionUiEnabled, false)
                compare(action().visible, false)
                verify(item("assistantSend").enabled, "normal Chat remains available")
                compare(ordinaryUiFixture.postCount(), 0)
                return
            }
            compare(studio.ordinaryWholeSubmissionUiEnabled, true)
            compare(ordinaryUiFixture.postCount(), 3, "prior independent recognition only")

            // Navigation from the actual recognized list opens/focuses
            // the existing composer. It grants no new request.
            const recognizedBefore = snapshot(eligible)
            mouseClick(item("sourceRecognitionOpen"))
            const recognitionDialog = item("sourceRecognitionDialog")
            tryCompare(recognitionDialog, "visible", true)
            const entry = item("ordinaryWholeDraftFromRecognition", recognitionDialog)
            tryCompare(entry, "visible", true)
            mouseClick(entry)
            tryCompare(recognitionDialog, "visible", false)
            tryVerify(() => draft().activeFocus)
            assertNoEffect(eligible, recognizedBefore, 3)

            studio.activeConnectionId = ordinaryUiFixture.plannerConnection()
            // Enter remains ordinary Chat. Its local scope clarification
            // preserves the exact composer, never implicitly sends facts.
            draft().text = goal
            draft().forceActiveFocus()
            keyClick(Qt.Key_Return)
            tryVerify(() => studio.messages.some(message => message.role === "assistant" &&
                message.text.includes("请确认当前素材后生成草稿")))
            compare(draft().text, goal)
            compare(studio.project.clips.length, 0)
            compare(ordinaryUiFixture.postCount(), 3)
            // Native asset selection remains explicit. The current pilot
            // cannot widen this selected tile to the entire imported bin.
            const aid = studio.assets[0].id
            const tile = item("assetTile-" + aid)
            mouseClick(tile, Math.min(tile.width - 4, 20), 20)
            tryCompare(action(), "enabled", false)
            verify(action().text.includes("取消素材选择"))
            mouseClick(tile, Math.min(tile.width - 4, 20), 20, Qt.LeftButton, Qt.ControlModifier)
            tryCompare(action(), "enabled", true)

            // Read/hold/clarification is visible; do not silently go to a
            // model or erase the editable user composer.
            const before = snapshot(eligible)
            openDraft("先不要剪，给个建议")
            compare(modal().consentState, "clarify")
            compare(item("ordinaryWholeStatus", modal()).text, "请明确剪辑目标")
            compare(item("ordinaryWholeConfirm", modal()).visible, false)
            dismiss()
            compare(draft().text, "先不要剪，给个建议")
            assertNoEffect(eligible, before, 3)

            openDraft(goal)
            compare(modal().consentState, "consent_required")
            capture("ordinary-consent-wide")
            compare(typeof modal().disclosure.token, "undefined")
            verify(modal().generation > 0)
            compare(item("ordinaryWholeScopeLabel", modal()).text, "全部已导入视频 · 3 个")
            compare(item("ordinaryWholeModel", modal()).text, "edit-model")
            compare(item("ordinaryWholeEndpoint", modal()).text, ordinaryUiFixture.actualEndpoint())
            verify(item("ordinaryWholeDataDisclosure", modal()).text.includes("原声摘要"))
            compare(item("ordinaryWholeBudgetDisclosure", modal()).text, "最多 2 次 · 不发送原片")
            compare(item("ordinaryWholeGoal", modal()).text, goal)
            verify(item("ordinaryWholeConfirm", modal()).enabled)
            verify(item("assistantSend").enabled, "separate generic Chat action still exists")
            assertNoEffect(eligible, before, 3)

            // Escape is a native modal cancellation; exact current draft
            // and recognized project stay unchanged.
            const oldGeneration = modal().generation
            item("ordinaryWholeDismiss", modal()).forceActiveFocus()
            keyClick(Qt.Key_Escape)
            tryCompare(modal(), "visible", false)
            compare(draft().text, goal)
            assertNoEffect(eligible, before, 3)

            // Stale view generation cannot confirm or revoke a new
            // consent for the same goal; no raw native token is exposed.
            openDraft(goal)
            verify(modal().generation !== oldGeneration)
            compare(studio.confirmOrdinaryWholeSubmissionUi(goal, oldGeneration).state, "stale")
            verify(item("ordinaryWholeConfirm", modal()).enabled)
            assertNoEffect(eligible, before, 3)
            // A changed draft cannot silently alter the disclosed goal.
            draft().text = "剪个自然的短片"
            tryCompare(modal(), "consentState", "stale")
            compare(item("ordinaryWholeConfirm", modal()).enabled, false)
            dismiss()
            compare(draft().text, "剪个自然的短片")
            assertNoEffect(eligible, before, 3)

            // Route A->B->A while the actual modal is visible is stale.
            openDraft(goal)
            studio.activeConnectionId = ordinaryUiFixture.visionConnection()
            studio.activeConnectionId = ordinaryUiFixture.plannerConnection()
            tryCompare(modal(), "consentState", "stale")
            compare(item("ordinaryWholeConfirm", modal()).enabled, false)
            dismiss()
            compare(draft().text, goal)
            assertNoEffect(eligible, before, 3)

            // A project switch during consent revokes the old scope and
            // cannot wipe or submit the new project's independent draft.
            openDraft(goal)
            studio.openProject(missing)
            studio.activeConnectionId = ordinaryUiFixture.plannerConnection()
            tryCompare(studio, "projectId", missing)
            tryCompare(modal(), "consentState", "stale")
            compare(item("ordinaryWholeConfirm", modal()).enabled, false)
            const missingBefore = snapshot(missing)
            dismiss()
            compare(draft().text, "")
            assertNoEffect(missing, missingBefore, 3)
            // Missing completed recognition has an explicit existing-list
            // route, never a hidden recognition job.
            openDraft(goal)
            compare(modal().consentState, "recognition_required")
            compare(item("ordinaryWholeConfirm", modal()).visible, false)
            mouseClick(item("ordinaryWholeRecognize", modal()))
            tryCompare(modal(), "visible", false)
            const recognitionAgain = item("sourceRecognitionDialog")
            tryCompare(recognitionAgain, "visible", true)
            mouseClick(item("sourceRecognitionDismiss", recognitionAgain))
            tryCompare(recognitionAgain, "visible", false)
            compare(draft().text, goal)
            assertNoEffect(missing, missingBefore, 3)

            // Returning leaves the old composer intact. The explicitly
            // approved native action (not Enter/Chat) alone permits a job.
            studio.openProject(eligible)
            studio.activeConnectionId = ordinaryUiFixture.plannerConnection()
            tryCompare(studio, "projectId", eligible)
            tryCompare(draft(), "text", goal)
            const actualBefore = snapshot(eligible)
            // Native workbench minimum geometry, with the same consent
            // details and fixed actions rather than a wide-only layout.
            app.width = 950
            app.height = 640
            // Wait for the actual QQuickWindow content resize rather than
            // accepting a screenshot cropped from the previous wide frame.
            tryVerify(() => Math.abs(app.contentItem.width - 950) < 1 &&
                Math.abs(app.contentItem.height - 640) < 1, 5000, "actual native content resized")
            tryCompare(item("editingWorkspace"), "compactWorkbench", true, 5000)
            waitForPolish(app.contentItem)
            openDraft(goal)
            verify(modal().width <= app.width - 32 && modal().height <= app.height - 32)
            tryVerify(() => modal().x >= 16 && modal().y >= 16 &&
                modal().x + modal().width <= app.contentItem.width - 16 &&
                modal().y + modal().height <= app.contentItem.height - 16 &&
                Math.abs(modal().x + modal().width / 2 - app.contentItem.width / 2) < 2 &&
                Math.abs(modal().y + modal().height / 2 - app.contentItem.height / 2) < 2,
                5000, "actual compact viewport-centred consent popup")
            console.info("ORDINARY_COMPACT_GEOMETRY", app.contentItem.width, app.contentItem.height,
                         modal().x, modal().y, modal().width, modal().height)
            verify(item("ordinaryWholeConfirm", modal()).enabled)
            capture("ordinary-consent-compact")
            assertNoEffect(eligible, actualBefore, 3)
            mouseClick(item("ordinaryWholeConfirm", modal()))
            tryCompare(modal(), "visible", false)
            tryCompare(draft(), "text", "")
            tryVerify(() => ordinaryUiFixture.postCount() === 4, 30000)
            tryVerify(() => ordinaryUiFixture.pendingPurpose() === "plan", 30000)
            verify(ordinaryUiFixture.respondPlan())
            tryVerify(() => ordinaryUiFixture.pendingPurpose() === "review", 30000)
            compare(ordinaryUiFixture.postCount(), 5)
            verify(ordinaryUiFixture.respondReview())
            tryVerify(() => ordinaryUiFixture.outcome().status === "completed", 30000)
            const result = ordinaryUiFixture.outcome()
            compare(result.ownerText, goal)
            compare(result.clipCount, 2)
            compare(result.revisionDelta, 1)
            verify(result.verified && result.receipt && result.originals && result.noExport && !result.qualityClaim)
            compare(studio.project.clips.length, 2)
            tryCompare(action(), "visible", false)
            compare(ordinaryUiFixture.postCount(), 5)
        }
    }
}
