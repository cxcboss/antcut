import QtQuick
import QtTest
import "../../ui" as Ant
Item {
    Ant.Main { id: app; visible: true; width: 1370; height: 850 }
    TestCase {
        name: "NormalDraftIntentNativeUI"
        when: windowShown
        function item(name, parent = app.contentItem) {
            const lookup = () => findChild(parent, name) || (parent === app.contentItem ? findChild(app, name) : null)
            tryVerify(() => !!lookup(), 8000, name)
            return lookup()
        }
        function test_normalSendAndFastReview() {
            tryCompare(studio, "projectId", selectionUiFixture.project())
            const before = JSON.stringify(selectionUiFixture.snapshot())
            const draft = item("assistantDraft")
            const goal = "帮我剪一个有节奏的短片"
            draft.text = goal
            verify(studio.normalDraftIntentEnabled)
            mouseClick(item("assistantSend"))
            const modal = item("readOnlyIntentProposalDialog")
            tryCompare(modal, "proposalState", "consent_required")
            compare(modal.disclosure.projectedText, goal)
            compare(modal.tokens.length, 5)
            compare(selectionUiFixture.postCount(), 0)
            mouseClick(item("readOnlyIntentConfirm", modal))
            // Actual 1ms responder returns immediately on real POST. Do not
            // synthesize Popup signals or alter original transition duration.
            tryVerify(() => selectionUiFixture.responded(), 30000)
            tryCompare(modal, "proposalState", "review_required", 30000)
            verify(modal.visible && modal.review.requiresExplicitConfirmation)
            compare(selectionUiFixture.postCount(), 1)
            mouseClick(item("readOnlyIntentConfirm", modal))
            tryCompare(modal, "visible", false)
            tryVerify(() => selectionUiFixture.outcome().status === "completed", 30000)
            const outcome = selectionUiFixture.outcome()
            verify(outcome.noWrite && outcome.notVerified && outcome.receipt && outcome.sourcesUnchanged && outcome.exportsEmpty)
            compare(JSON.stringify(selectionUiFixture.snapshot()), before)
            compare(studio.project.clips.length, 0)
            compare(selectionUiFixture.postCount(), 1)
        }
    }
}
