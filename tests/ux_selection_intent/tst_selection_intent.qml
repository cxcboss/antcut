import QtQuick
import QtTest
import "../../ui" as Ant
Item {
    Ant.Main { id: app; visible: true; width: 1370; height: 850 }
    TestCase {
        name: "SelectionIntentNativeUI"
        when: windowShown
        function item(name, parent = app.contentItem) {
            const lookup = () => findChild(parent, name) || (parent === app.contentItem ? findChild(app, name) : null)
            tryVerify(() => !!lookup(), 8000, name)
            return lookup()
        }
        function capture(name) {
            if (selectionUiCaptureDirectory) {
                waitForPolish(app.contentItem)
                grabImage(app.contentItem).save(selectionUiCaptureDirectory + "/" + name + ".png")
            }
        }
        function test_scopeAndReadOnly() {
            tryCompare(studio, "projectId", selectionUiFixture.project())
            const draft = item("assistantDraft")
            const goal = "帮我把画面和声音安排得自然些"
            draft.text = goal
            compare(studio.readOnlyIntentProposalUiEnabled, selectionUiFixture.enabledFixture())
            const action = item("readOnlyIntentProposalOpen")
            if (!selectionUiFixture.enabledFixture()) {
                compare(action.visible, false)
                verify(item("assistantSend").enabled)
                compare(selectionUiFixture.postCount(), 0)
                return
            }
            const before = JSON.stringify(selectionUiFixture.snapshot())
            tryVerify(() => action.visible && action.enabled)
            mouseClick(action)
            const modal = item("readOnlyIntentProposalDialog")
            tryCompare(modal, "visible", true)
            compare(modal.proposalState, "consent_required")
            compare(modal.tokens.length, 0)
            compare(modal.disclosure.rows.length, 3)
            verify(!item("readOnlyIntentConfirm", modal).enabled)
            compare(selectionUiFixture.postCount(), 0)
            capture("selection-wide")
            app.width = 950
            app.height = 640
            waitForPolish(app.contentItem)
            verify(modal.width <= app.width && modal.height <= app.height)
            capture("selection-narrow")
            // ESC cancels the scope/consent without losing the composer.
            keyClick(Qt.Key_Escape)
            tryCompare(modal, "visible", false)
            compare(draft.text, goal)
            compare(JSON.stringify(selectionUiFixture.snapshot()), before)
            mouseClick(action)
            tryCompare(modal, "visible", true)
            const rows = modal.disclosure.rows
            for (let i = 0; i < rows.length; ++i) {
                if (rows[i].kind === "audio" || (rows[i].kind === "video" && rows[i].name.indexOf("unselected") < 0))
                    mouseClick(item("readOnlyIntentSourceChoice-" + i, modal))
            }
            compare(modal.tokens.length, 2)
            mouseClick(item("readOnlyIntentConfirm", modal))
            tryCompare(modal, "visible", false)
            tryVerify(() => selectionUiFixture.pending(), 30000)
            compare(selectionUiFixture.postCount(), 1)
            verify(selectionUiFixture.respond())
            tryVerify(() => selectionUiFixture.outcome().status === "completed", 30000)
            const outcome = selectionUiFixture.outcome()
            verify(outcome.noWrite && outcome.notVerified && outcome.receipt && outcome.sourcesUnchanged && outcome.exportsEmpty)
            compare(JSON.stringify(selectionUiFixture.snapshot()), before)
            compare(studio.project.clips.length, 0)
            compare(selectionUiFixture.postCount(), 1)
        }
    }
}
