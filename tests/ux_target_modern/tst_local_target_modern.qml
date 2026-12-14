import QtQuick
import QtTest
import "../../ui" as Ant

Item {
  Ant.Main { id: app; width:1200; height:820; visible:true }
  TestCase {
    name:"ModernLocalTargetEditor"; when:windowShown
    function object(n){tryVerify(()=>!!findChild(app.contentItem,n),8000,n);return findChild(app.contentItem,n)}
    function stable(x) {
      if (x===null || typeof x!=="object") return x
      if (Array.isArray(x) || (typeof x.length==="number" && typeof x.map==="function"))
        return Array.prototype.map.call(x,stable)
      const y={}; Object.keys(x).sort().forEach(k=>y[k]=stable(x[k])); return y
    }
    function same(x,y,label){compare(JSON.stringify(stable(x)),JSON.stringify(stable(y)),label)}
    function saved(pid){return inspectorFixture.strictSavedSnapshot(pid)}
    function activeHistory(){return stable(studio.history.filter(h=>!h.undone))}
    function send(pid,prompt,before) {
      const prior=inspectorFixture.strictJobIds(pid)
      const messages=studio.messages.filter(m=>m.role==="assistant").length
      object("assistantDraft").text=prompt; object("assistantSend").clicked()
      tryVerify(()=>!studio.busy&&studio.messages.filter(m=>m.role==="assistant").length>messages,18000,prompt)
      const evidence=inspectorFixture.strictTurnEvidence(pid,prompt,prior,before)
      compare(evidence.count,1,"one actual native job: "+prompt)
      return evidence
    }
    function noWrite(pid,prompt) {
      const before=saved(pid), history=activeHistory()
      const ai=send(pid,prompt,before)
      verify(!ai.saved&&!ai.round&&!ai.stepApplied&&!ai.deltaApplied&&!ai.outcomePartial,prompt)
      compare(saved(pid).hash,before.hash,prompt+" native snapshot")
      same(studio.project.clips,before.document.clips,prompt+" UI")
      same(activeHistory(),history,prompt+" history")
      console.info("REFUSAL_NO_TIMELINE_MUTATION",prompt)
    }
    function test_realSendThenUndo(){
      studio.activeConnectionId="local";studio.newProject("目标核验现代补充")
      const pid=studio.project.id
      studio.importUrls([fixtureFiles[0],fixtureFiles[1],portraitPreviewFixture])
      let video=()=>studio.project.clips.filter(c=>c.track==="video").sort((a,b)=>a.startMs-b.startMs)
      tryVerify(()=>video().length===3&&!studio.busy,20000)
      let ids=video().map(c=>c.id)
      const initial=saved(pid)
      studio.setClipSelection([ids[0]],ids[0]);media.seek(100)
      let entry=object("assistantDraft");entry.text="删除第3个视频"
      object("assistantSend").clicked()
      tryVerify(()=>!studio.busy&&video().length===2,15000)
      const removed=ids.map((id,i)=>video().some(c=>c.id===id)?0:i+1).filter(x=>x>0)
      console.info("REAL_TIMELINE_REMOVED_ORDINAL",removed.join(","))
      compare(removed.join(","),"3")
      studio.undo()
      tryVerify(()=>video().length===3,3000)
      compare(video().map(c=>c.id).join(","),ids.join(","))
      same(saved(pid).document.clips,initial.document.clips,"actual delete undo exact rows")
      same(saved(pid).document.assets,initial.document.assets,"actual delete undo assets")
      console.info("UNDO_RESTORED_3_IDS",true)

      noWrite(pid,"把第9段音乐静音")

      // Explicit head trim is now a supported native operation, and must
      // commit exactly one scoped edit. Preserve the selected-but-unrequested
      // first clip and the entire third clip, using baseline-derived values.
      studio.setClipSelection([ids[0]],ids[0]);media.seek(100)
      const before=saved(pid),historyBefore=activeHistory()
      const target=before.document.clips.find(c=>c.id===ids[1])
      verify(target.durationMs>1000)
      verify(target.speed===undefined||target.speed===null||target.speed===1)
      const actual=send(pid,"删除第二个视频开头1秒",before),after=saved(pid)
      compare(actual.status,"completed"); verify(actual.saved); verify(actual.round)
      compare(actual.stepCount,1); compare(actual.step.command.type,"trim")
      compare(actual.step.command.clipId,target.id)
      verify(actual.stepApplied&&actual.deltaApplied&&actual.exactParity&&actual.exactRowsVerified)
      compare(actual.beforeHash,before.hash);compare(actual.afterHash,after.hash)
      compare(actual.receipt.beforeHash,before.hash);compare(actual.receipt.afterHash,after.hash)
      compare(actual.receipt.projectId,pid);compare(actual.receipt.stepId,actual.step.stepId)
      compare(actual.afterRevision,actual.beforeRevision+1)
      compare(actual.receipt.beforeRevision,actual.beforeRevision)
      compare(actual.receipt.afterRevision,actual.afterRevision)
      compare(actual.receipt.exactResultRows.length,1)
      compare(actual.receipt.exactResultRows[0].id,target.id)
      verify(String(actual.receipt.exactResultRows[0].rowHash).length===64)
      const expected=JSON.parse(JSON.stringify(target))
      expected.inMs=target.inMs+1000;expected.durationMs=target.durationMs-1000
      expected.sourceDurationMs=expected.durationMs
      if(!Object.prototype.hasOwnProperty.call(expected,"speed"))expected.speed=null
      same(after.document.clips,before.document.clips.map(c=>c.id===target.id?expected:c),"complete exact native rows")
      same(after.document.clips.find(c=>c.id===ids[0]),before.document.clips.find(c=>c.id===ids[0]),"unrequested first")
      same(after.document.clips.find(c=>c.id===ids[2]),before.document.clips.find(c=>c.id===ids[2]),"unrequested third")
      same(after.document.assets,before.document.assets,"all material asset rows")
      same(studio.project.clips,after.document.clips,"UI/store exact native parity")
      const historyAfter=activeHistory()
      compare(historyAfter.length,historyBefore.length+1)
      compare(historyAfter[0].roundId,actual.jobId)
      compare(historyAfter[0].actor,"AI")
      same(historyAfter.slice(1),historyBefore,"one native edit, prior active history identical")
      console.info("MODERN_EXACT_HEAD_TRIM_RECEIPT",actual.jobId,actual.step.stepId,actual.beforeRevision,actual.afterRevision)
      studio.undo()
      tryVerify(()=>JSON.stringify(stable(studio.project.clips))===JSON.stringify(stable(before.document.clips)),4000)
      const undone=saved(pid)
      same(undone.document.clips,before.document.clips,"one undo exact three native rows")
      same(undone.document.assets,before.document.assets,"undo preserves all assets")
      compare(undone.document.revision,after.document.revision+1)
      same(activeHistory(),historyBefore,"one undo restores prior active history")
      console.info("MODERN_EXACT_HEAD_TRIM_SINGLE_UNDO",true)

      const assistantBefore=studio.messages.filter(m=>m.role==="assistant").map(m=>m.id)
      noWrite(pid,"怎么删除第3个视频？")
      verify(studio.messages.some(m=>m.role==="assistant"&&!assistantBefore.includes(m.id)&&String(m.text||"").includes("Delete")))
      console.info("READONLY_CONCRETE_HELP",true)

      // Keep both original race hooks and their no-write assertion. Check
      // the actual persisted rows and active history in addition to count.
      for(const when of ["plan","execute"]){
        const beforeRace=saved(pid),raceHistory=activeHistory()
        inspectorFixture.changeTargetRevisionOn(pid,when)
        entry.text="删除第3个视频";object("assistantSend").clicked()
        tryVerify(()=>inspectorFixture.didChangeTargetRevision(),10000,"race "+when)
        tryVerify(()=>!studio.busy,12000,"settled "+when)
        compare(inspectorFixture.targetRacePersistedVideoCount(pid),3,when)
        same(saved(pid).document.clips,beforeRace.document.clips,when+" exact saved rows")
        same(saved(pid).document.assets,beforeRace.document.assets,when+" exact saved assets")
        same(activeHistory(),raceHistory,when+" no active edit")
        console.info("STALE_SNAPSHOT_NO_WRITE",when)
      }
    }
  }
}
