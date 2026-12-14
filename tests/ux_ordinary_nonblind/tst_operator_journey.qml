import QtQuick
import QtTest
import "../../ui" as Ant

Item {
    Ant.Main { id: app; visible: true; width: 1370; height: 850 }
    TestCase {
        name: "OrdinaryNonblindNativeJourney"
        when: windowShown
        function item(name, parent = null) {
            const find = () => parent ? findChild(parent, name) :
                (findChild(app.contentItem, name) || findChild(app, name))
            tryVerify(() => !!find(), 8000, name)
            return find()
        }
        function terminal(status) {
            return ["completed", "failed", "cancelled", "paused", "awaiting_input"].includes(status)
        }
        function capture(name) {
            waitForPolish(app.contentItem)
            // Qt QuickTest save() returns void. The actual operator runner
            // verifies the required image bytes and dimensions here and independently.
            grabImage(app.contentItem).save(nonblindCaptureDirectory + "/" + name + ".png")
            tryVerify(() => nonblindFixture.captured(name, Math.round(app.contentItem.width),
                Math.round(app.contentItem.height)), 5000, "actual decoded capture: " + name)
        }
        function test_nonblindOperatorJourney() {
            tryCompare(studio, "projectId", nonblindFixture.project())
            app.requestActivate()
            waitForPolish(app.contentItem)
            compare(nonblindFixture.postCount(), 0)
            // Existing visible recognition lane: opening/preview alone
            // does not authorize actual JPEG requests.
            mouseClick(item("sourceRecognitionOpen"))
            const recognized = item("sourceRecognitionDialog")
            tryCompare(recognized, "visible", true)
            const start = item("sourceRecognitionStart", recognized)
            tryVerify(() => start.visible && start.enabled)
            mouseClick(start)
            const confirmRecognition = item("sourceRecognitionConfirm", recognized)
            tryVerify(() => confirmRecognition.visible && confirmRecognition.enabled, 30000)
            compare(nonblindFixture.postCount(), 0)
            capture("explicit-recognition-consent")
            mouseClick(confirmRecognition)
            // Actual files are driven by independently supplied candidate
            // responses. No fixture answer, auto retry or expected art.
            tryVerify(() => terminal(nonblindFixture.recognitionStatus()), 360000)
            const recognitionStatus = nonblindFixture.recognitionStatus()
            capture("recognition-terminal")
            if (recognitionStatus !== "completed") {
                const result = nonblindFixture.finalize("recognition_" + recognitionStatus, false)
                verify(result.integrity && !result.nativeSaved)
                return
            }
            // Continue from the visible list. No additional recognition
            // starts when entering the existing ordinary composer.
            const proceed = item("ordinaryWholeDraftFromRecognition", recognized)
            if (proceed.visible) mouseClick(proceed)
            else mouseClick(item("sourceRecognitionDismiss", recognized))
            tryCompare(recognized, "visible", false)
            studio.activeConnectionId = nonblindFixture.plannerConnection()
            app.width = 950
            app.height = 640
            tryVerify(() => Math.abs(app.contentItem.width - 950) < 1 &&
                Math.abs(app.contentItem.height - 640) < 1, 5000, "actual native content resized")
            tryCompare(item("editingWorkspace"), "compactWorkbench", true, 5000)
            waitForPolish(app.contentItem)
            const goal = nonblindFixture.goal()
            const draft = item("assistantDraft")
            draft.text = goal
            const action = item("ordinaryWholeDraftOpen")
            tryVerify(() => action.visible && action.enabled)
            const previousPosts = nonblindFixture.postCount()
            mouseClick(action)
            const dialog = item("ordinaryWholeDraftDialog")
            tryCompare(dialog, "visible", true)
            compare(nonblindFixture.postCount(), previousPosts)
            tryVerify(() => dialog.x >= 16 && dialog.y >= 16 &&
                dialog.x + dialog.width <= app.contentItem.width - 16 &&
                dialog.y + dialog.height <= app.contentItem.height - 16 &&
                Math.abs(dialog.x + dialog.width / 2 - app.contentItem.width / 2) < 2 &&
                Math.abs(dialog.y + dialog.height / 2 - app.contentItem.height / 2) < 2,
                5000, "actual compact viewport-centred consent popup")
            capture("ordinary-current-scope-consent")
            if (dialog.consentState !== "consent_required") {
                const state = dialog.consentState
                mouseClick(item("ordinaryWholeDismiss", dialog))
                tryCompare(dialog, "visible", false)
                const result = nonblindFixture.finalize("admission_" + state, false)
                verify(result.integrity && !result.nativeSaved)
                return
            }
            compare(dialog.disclosure.sourceCount, 3)
            compare(dialog.disclosure.model, "edit-model")
            compare(dialog.disclosure.maxRequests, 2)
            compare(typeof dialog.disclosure.token, "undefined")
            compare(item("ordinaryWholeGoal", dialog).text, goal)
            // The human operator's single explicit affirmative action.
            mouseClick(item("ordinaryWholeConfirm", dialog))
            tryCompare(dialog, "visible", false)
            tryVerify(() => terminal(nonblindFixture.draftStatus()), 240000)
            capture("ordinary-native-terminal")
            // A separate explicit harness export/undo is diagnostic only.
            // A valid partial/no-write is reported as such, not a success.
            const result = nonblindFixture.finalize("draft_" + nonblindFixture.draftStatus(), true)
            verify(result.integrity, "native receipt/source/undo/export invariants; no aesthetic oracle")
            verify(!(result.completedVerified && result.partialUnverified))
            compare(nonblindFixture.postCount() <= 5, true)
        }
    }
}
