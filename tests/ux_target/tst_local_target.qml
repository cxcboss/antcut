import QtQuick
import QtTest
import "../../ui" as Ant
Item {
  Ant.Main { id: app; width:1200; height:820; visible:true}
  TestCase {
    name:"LocalTargetEditor"; when:windowShown
    function object(n){tryVerify(()=>!!findChild(app.contentItem,n),8000,n);return findChild(app.contentItem,n)}
    function test_realSendThenUndo(){
      studio.activeConnectionId="local";studio.newProject("目标核验")
      studio.importUrls([fixtureFiles[0],fixtureFiles[1],portraitPreviewFixture])
      let video=()=>studio.project.clips.filter(c=>c.track==="video").sort((a,b)=>a.startMs-b.startMs)
      tryVerify(()=>video().length===3,20000)
      let ids=video().map(c=>c.id)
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
      console.info("UNDO_RESTORED_3_IDS",true)
      const snapshot=JSON.stringify(studio.project.clips)
      for (const prompt of ["把第9段音乐静音","删除第二个视频开头1秒","怎么删除第3个视频？"]) {
         const pairs=studio.messages.filter(m=>m.role==="assistant").length
         entry.text=prompt; object("assistantSend").clicked()
         tryVerify(()=>!studio.busy && studio.messages.filter(m=>m.role==="assistant").length>pairs,18000,prompt)
         compare(JSON.stringify(studio.project.clips),snapshot,prompt)
         if (prompt.startsWith("怎么")) {
             verify(studio.messages.some(m=>m.role==="assistant" && String(m.text||"").includes("Delete")))
             console.info("READONLY_CONCRETE_HELP",true)
         }
         console.info("REFUSAL_NO_TIMELINE_MUTATION",prompt)
      }

      for (const when of ["plan","execute"]) {
         const before=studio.messages.filter(m=>m.role==="assistant").length, pid=studio.project.id
         inspectorFixture.changeTargetRevisionOn(pid,when)
         entry.text="删除第3个视频";object("assistantSend").clicked()
         tryVerify(()=>inspectorFixture.didChangeTargetRevision(),10000,"race "+when)
         tryVerify(()=>!studio.busy,12000,"settled "+when)
         compare(inspectorFixture.targetRacePersistedVideoCount(pid),3,when)
         console.info("STALE_SNAPSHOT_NO_WRITE",when)
      }
    }
  }
}
