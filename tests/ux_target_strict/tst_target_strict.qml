import QtQuick
import QtTest
import "../../ui" as Ant

Item {
    Ant.Main { id: app; width: 1200; height: 820; visible: true }
    TestCase {
        name: "StrictLocalTargetEditor"; when: windowShown
        function object(n) {
            tryVerify(()=>!!findChild(app.contentItem,n),8000,n)
            return findChild(app.contentItem,n)
        }
        // Normalize key order, never omit fields or relax row equality.
        function stable(x) {
            if (x===null || typeof x!=="object") return x
            // QVariantList is a live array-like wrapper in QV4; compare ordered values.
            if (Array.isArray(x) || (typeof x.length==="number" && typeof x.map==="function")) return Array.prototype.map.call(x,stable)
            const y={}
            Object.keys(x).sort().forEach(k=>y[k]=stable(x[k]))
            return y
        }
        function same(x,y,label) { compare(JSON.stringify(stable(x)),JSON.stringify(stable(y)),label) }
        function videos(doc) { return doc.clips.filter(c=>c.track==="video").sort((a,b)=>a.startMs-b.startMs) }
        function row(doc,id) { return doc.clips.find(c=>c.id===id) }
        function snapshot(pid) { return inspectorFixture.strictSavedSnapshot(pid) }
        function send(pid,prompt,before) {
            const prior=inspectorFixture.strictJobIds(pid)
            const messages=studio.messages.filter(m=>m.role==="assistant").length
            object("assistantDraft").text=prompt
            object("assistantSend").clicked()
            tryVerify(()=>!studio.busy&&studio.messages.filter(m=>m.role==="assistant").length>messages,18000,prompt)
            const evidence=inspectorFixture.strictTurnEvidence(pid,prompt,prior,before)
            compare(evidence.count,1,"one actual native job for "+prompt)
            return evidence
        }
        function test_preciseHeadTrimReceiptAndUndo() {
            studio.activeConnectionId="local"
            studio.newProject("精确目标与事务凭证"); const pid=studio.project.id
            studio.importUrls([fixtureFiles[0],fixtureFiles[1],portraitPreviewFixture])
            tryVerify(()=>videos(studio.project).length===3&&!studio.busy,20000)
            const before=snapshot(pid),original=videos(before.document)
            const target=original[1],first=original[0],last=original[2]
            verify(target.durationMs>1000)
            studio.setClipSelection([first.id],first.id); media.seek(100)
            const prompt="删除第二个视频开头1秒"
            const actual=send(pid,prompt,before),after=snapshot(pid)
            compare(actual.status,"completed"); verify(actual.saved); verify(actual.round)
            compare(actual.stepCount,1)
            compare(actual.step.command.type,"trim"); compare(actual.step.command.clipId,target.id)
            verify(actual.stepApplied && actual.deltaApplied && actual.exactParity && actual.exactRowsVerified)
            compare(actual.beforeHash,before.hash); compare(actual.afterHash,after.hash)
            compare(actual.receipt.beforeHash,before.hash); compare(actual.receipt.afterHash,after.hash)
            compare(actual.receipt.projectId,pid); compare(actual.receipt.stepId,actual.step.stepId)
            compare(actual.afterRevision,actual.beforeRevision+1)
            compare(actual.receipt.beforeRevision,actual.beforeRevision)
            compare(actual.receipt.afterRevision,actual.afterRevision)
            compare(actual.receipt.exactResultRows.length,1)
            compare(actual.receipt.exactResultRows[0].id,target.id)
            verify(String(actual.receipt.exactResultRows[0].rowHash).length===64)
            const expected=JSON.parse(JSON.stringify(target))
            expected.inMs=target.inMs+1000; expected.durationMs=target.durationMs-1000
            // The established native unit-speed trim representation records
            // sourceDurationMs and materializes a missing speed as JSON null.
            expected.sourceDurationMs=expected.durationMs
            if (!Object.prototype.hasOwnProperty.call(expected,"speed")) expected.speed=null
            same(row(after.document,target.id),expected,"exact target row and native interval fields")
            compare(videos(after.document).length,3)
            same(after.document.clips,before.document.clips.map(c=>c.id===target.id?expected:c),"complete protected clip rows")
            same(after.document.assets,before.document.assets,"complete asset rows")
            same(row(after.document,first.id),first,"selected but not requested")
            same(row(after.document,last.id),last,"unrelated third clip")
            same(studio.project.clips,after.document.clips,"UI matches durable native Store")
            studio.undo()
            tryVerify(()=>JSON.stringify(stable(studio.project.clips))===JSON.stringify(stable(before.document.clips)),4000)
            same(snapshot(pid).document.clips,before.document.clips,"real stored undo")
            studio.redo()
            tryVerify(()=>JSON.stringify(stable(studio.project.clips))===JSON.stringify(stable(after.document.clips)),4000)
            same(snapshot(pid).document.clips,after.document.clips,"real stored redo")
            console.info("STRICT_TARGET_TRIM_RECEIPT_UNDO_REDO",actual.jobId,actual.step.stepId)
            // Independent no-write turns retain the current exact draft.
            for(const negative of ["把第9段音乐静音","怎么删除第3个视频？","不要删除第2段视频开头1秒","选中的第2段视频静音"]) {
                studio.setClipSelection([first.id],first.id)
                const preserved=snapshot(pid)
                const n=send(pid,negative,preserved)
                verify(!n.saved&&!n.round&&!n.stepApplied&&!n.deltaApplied,negative+" no native write")
                verify(!n.outcomePartial,negative+" no partial mutation")
                compare(snapshot(pid).hash,preserved.hash,negative+" persisted snapshot")
                same(studio.project.clips,preserved.document.clips,negative+" UI snapshot")
                console.info("STRICT_NEGATIVE_NO_WRITE",negative,n.status)
            }
            // Original pilot-specific race fixture remains unchanged in the old
            // test. These exact native transaction checks do not substitute for it.
        }
    }
}
