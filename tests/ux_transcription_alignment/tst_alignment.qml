import QtQuick
import QtTest
import "../../ui" as Ant

Item {
    Ant.Main { id: app; width: 1370; height: 850; visible: true }
    TestCase {
        name: "NativeTranscriptionAlignment"
        when: windowShown
        function item(name, parent=app.contentItem) {
            tryVerify(()=>!!findChild(parent,name),8000,name)
            return findChild(parent,name)
        }
        function same(a,b,why) { compare(JSON.stringify(a),JSON.stringify(b),why) }
        function doc() { return alignmentFixture.snapshot(studio.project.id) }
        function row(d,id) { return d.clips.find(c=>c.id===id) }
        function cues(d,id) { return d.clips.filter(c=>c.track==="subtitle"&&c.transcribedFrom===id) }
        function stablePeers(before,after,id) {
            same(after.assets,before.assets,"all assets unchanged")
            same(after.clips.filter(c=>c.transcribedFrom!==id),
                 before.clips.filter(c=>c.transcribedFrom!==id),"all other clip rows preserved")
        }
        function recognize(id) {
            const old=cues(doc(),id)
            const block=item("timelineClip-"+id)
            const tracks=item("timelineTrackScroll")
            const pos=block.mapToItem(tracks,Math.min(block.width/2,18),block.height/2)
            tracks.contentX=Math.max(0,Math.min(tracks.contentWidth-tracks.width,tracks.contentX+pos.x-tracks.width/2))
            tracks.contentY=Math.max(0,Math.min(tracks.contentHeight-tracks.height,tracks.contentY+pos.y-tracks.height/2))
            waitForPolish(app.contentItem)
            const target=block.mapToItem(tracks,Math.min(block.width/2,18),block.height/2)
            verify(target.x>0&&target.x<tracks.width&&target.y>0&&target.y<tracks.height,"timeline clip inside viewport")
            mouseClick(tracks,target.x,target.y,Qt.RightButton)
            tryCompare(studio,"selectedClipId",id)
            const menu=item("timelineClipMenu",app)
            tryCompare(menu,"visible",true)
            const action=Array.from({length:menu.count},(_,i)=>menu.itemAt(i)).find(x=>x?.objectName==="generateCaptionsItem")
            verify(!!action&&action.visible&&action.enabled,"native right-click caption action")
            mouseClick(action)
            // Native action starts real extraction synchronously; do not
            // accept a stale succeeded state from earlier recognition.
            tryVerify(()=>studio.transcriptionTasks[id]?.state==="running",10000)
            tryVerify(()=>studio.transcriptionTasks[id].state!=="running",120000)
            compare(studio.transcriptionTasks[id].state,"succeeded",studio.transcriptionTasks[id].message)
            const result=cues(doc(),id)
            verify(result.length>0,"real Whisper produced cues")
            console.info("NATIVE_RIGHTCLICK_TRANSCRIPTION",id,old.length,result.length)
        }
        function mapProof(d,id,inMs,startMs) {
            const clip=row(d,id), a=d.assets.find(x=>x.id===clip.assetId)
            compare(clip.inMs,inMs);compare(clip.startMs,startMs)
            verify(clip.inMs>0&&clip.startMs>0&&a.hasAudio)
            const list=cues(d,id).sort((x,y)=>x.startMs-y.startMs)
            verify(list.length>0)
            let last=0, best=list[0]
            const span=clip.sourceDurationMs||clip.durationMs
            for(const c of list) {
                const origin=c.transcriptionOriginal, ev=origin?.sourceEvidence
                verify(!!ev && ev.assetId===clip.assetId && String(ev.signature).length>0)
                verify(ev.text===c.text&&c.text.trim().length>0&&c.durationMs>0)
                verify(ev.startMs>=inMs&&ev.endMs>ev.startMs&&ev.endMs<=inMs+span)
                const from=Math.max(last,Math.round((ev.startMs-inMs)*clip.durationMs/span))
                const to=Math.round((ev.endMs-inMs)*clip.durationMs/span)
                compare(c.startMs,startMs+from,"actual source offset maps to actual timeline")
                compare(c.durationMs,to-from,"actual source span maps to actual timeline duration")
                compare(origin.startMs,c.startMs);compare(origin.durationMs,c.durationMs)
                verify(c.startMs>=startMs&&c.startMs+c.durationMs<=startMs+clip.durationMs)
                last=to
                if(c.durationMs>best.durationMs)best=c
            }
            verify(best.durationMs>=80,"stable decoded cue midpoint")
            console.info("NATIVE_TRANSCRIPTION_EXACT_MAP",id,inMs,startMs,list.length)
            return best
        }
        function exportFile(name) {
            studio.exportTo(alignmentFixture.outputUrl(name))
            tryVerify(()=>!media.exporting&&alignmentFixture.probe(name).streams?.length>0,90000)
            const p=alignmentFixture.probe(name)
            verify(p.streams.some(s=>s.codec_type==="video"&&s.width===320&&s.height===180))
            verify(p.streams.some(s=>s.codec_type==="audio"))
            const end=Math.max(...doc().clips.map(c=>c.startMs+c.durationMs))
            verify(Math.abs(Number(p.format.duration)-end/1000)<.16,"native export duration")
        }
        function test_nativeAlignment() {
            if(alignmentPhase==="cold") {
                tryCompare(studio.project,"id",alignmentProject,15000)
                verify(alignmentFixture.coldMatches(),"fresh process persisted exact clips/assets/media hashes")
                exportFile("cold")
                for(const t of alignmentFixture.coldTimes()) {
                    const mae=alignmentFixture.frameDifference("final","cold",t)
                    verify(mae>=0&&mae<2.0,"cold native decoded caption remains visible and in place")
                }
                verify(alignmentFixture.coldMatches(),"cold export did not edit project")
                console.info("NATIVE_TRANSCRIPTION_COLD_PASS")
                return
            }
            studio.newProject("Transcription alignment synthetic")
            studio.importUrls([alignmentVideo,alignmentAudio])
            tryVerify(()=>studio.project.clips.length===2,20000)
            const original=doc()
            const video=original.clips.find(c=>c.track==="video")
            const audio=original.clips.find(c=>c.track==="audio")
            verify(!!video&&!!audio&&video.assetId!==audio.assetId)
            verify(video.durationMs>4000&&audio.durationMs>4000,"padded actual spoken media")
            studio.perform("trim",{clipId:video.id,inMs:500,durationMs:video.durationMs-800})
            studio.perform("move",{clipId:video.id,startMs:1000,magnetic:false})
            const videoEnd=row(doc(),video.id).startMs+row(doc(),video.id).durationMs
            const audioStart=videoEnd+1500
            studio.perform("trim",{clipId:audio.id,inMs:700,durationMs:audio.durationMs-1000})
            studio.perform("move",{clipId:audio.id,startMs:audioStart})
            // Exports intentionally stop at the primary picture tail. Cover
            // the independent audio interval with an explicitly muted visual
            // peer, so the actual audio cue is inside the film, not a tail.
            studio.perform("addClip",{assetId:video.assetId,track:"video",startMs:audioStart,
                inMs:0,durationMs:row(doc(),audio.id).durationMs,volume:0})
            studio.perform("resize",{width:320,height:180,fps:25})
            studio.perform("subtitle",{text:"人手保留",startMs:100,durationMs:500})
            const initial=doc()
            compare(row(initial,video.id).inMs,500);compare(row(initial,video.id).startMs,1000)
            compare(row(initial,audio.id).inMs,700);compare(row(initial,audio.id).startMs,audioStart)
            const cover=initial.clips.find(c=>c.track==="video"&&c.id!==video.id)
            verify(!!cover&&cover.volume===0&&cover.startMs===audioStart&&cover.durationMs===row(initial,audio.id).durationMs)
            const manual=initial.clips.find(c=>c.track==="subtitle")
            verify(!!manual&&!manual.transcribedFrom)
            exportFile("baseline")

            recognize(video.id)
            const videoDone=doc(), videoCue=mapProof(videoDone,video.id,500,1000)
            stablePeers(initial,videoDone,video.id)
            verify(videoDone.revision>initial.revision)
            studio.undo();tryVerify(()=>cues(doc(),video.id).length===0,4000)
            same(doc().clips,initial.clips,"whole recognition undo")
            studio.redo();tryVerify(()=>cues(doc(),video.id).length>0,4000)
            same(doc().clips,videoDone.clips,"whole recognition redo")

            recognize(audio.id)
            const audioDone=doc(), audioCue=mapProof(audioDone,audio.id,700,audioStart)
            stablePeers(videoDone,audioDone,audio.id)
            studio.undo();tryVerify(()=>cues(doc(),audio.id).length===0,4000)
            same(doc().clips,videoDone.clips,"independent audio recognition undo")
            studio.redo();tryVerify(()=>cues(doc(),audio.id).length>0,4000)
            same(doc().clips,audioDone.clips,"independent audio recognition redo")
            // Real inline edit command of an existing generated video cue.
            // Re-recognition must preserve the owner edit and all audio cues.
            studio.perform("subtitle",{clipId:videoCue.id,text:"手工校正：请保留"})
            const edited=doc(), editedRow=row(edited,videoCue.id)
            compare(editedRow.text,"手工校正：请保留")
            compare(editedRow.startMs,videoCue.startMs);compare(editedRow.durationMs,videoCue.durationMs)
            recognize(video.id)
            const finalDoc=doc()
            stablePeers(edited,finalDoc,video.id)
            same(row(finalDoc,videoCue.id),editedRow,"actual manually corrected cue survives recognition")
            same(row(finalDoc,manual.id),manual,"independent manual caption preserved")
            exportFile("final")
            const times=[Math.round(editedRow.startMs+editedRow.durationMs/2),
                         Math.round(audioCue.startMs+audioCue.durationMs/2)]
            for(const t of times) {
                const mae=alignmentFixture.frameDifference("baseline","final",t)
                verify(mae>.15,"real exported pixels change at each actual caption cue")
            }
            const outside=alignmentFixture.frameDifference("baseline","final",Math.round(videoEnd+750))
            verify(outside>=0&&outside<2.0,"actual blank gap unaffected")
            verify(alignmentFixture.finishSeed(studio.project.id,times),"durable seed proof and source digests")
            console.info("NATIVE_TRANSCRIPTION_SEED_PASS")
        }
    }
}
