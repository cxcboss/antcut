import QtQuick
import QtTest
import "../../ui" as Ant

Item {
    Ant.Main { id: app; width: 1100; height: 720; visible: true }
    TestCase {
        name: "CandidateLocalProjectManagement"; when: windowShown
        function doc(id) { return inspectorFixture.journeySavedProject(id) }
        function waitReply(pid, n) {
            tryVerify(() => !studio.busy && studio.messages.filter(m => m.role==="assistant").length>n, 12000)
        }
        function test_adviceDoesNotMutate() {
            studio.activeConnectionId="local"; studio.newProject("咨询"); const pid=studio.project.id
            verify(studio.addCaption("保留",0)); const saved=JSON.stringify(doc(pid))
            for (const prompt of ["怎么把当前项目移至最近删除？","不要把当前项目移至最近删除"]) {
                const n=studio.messages.filter(m=>m.role==="assistant").length
                verify(studio.send(prompt));waitReply(pid,n)
                compare(JSON.stringify(doc(pid)),saved)
                if (prompt.startsWith("怎么")) {
                    const answer=studio.messages.filter(m=>m.role==="assistant").slice(-1)[0].text
                    verify(answer.includes("项目")&&answer.includes("菜单")&&answer.includes("移到最近删除")&&!answer.includes("Delete"),answer)
                }
            }
            console.info("PROJECT_ADVICE_AND_NEGATION_NO_WRITE",true)
        }
        function test_projectManagementDoesNotImportAttachedMedia() {
            studio.activeConnectionId="local"
            studio.newProject("管理附件隔离"); const pid=studio.project.id
            verify(studio.addCaption("保留",0))
            studio.attachUrls([fixtureFiles[0]])
            const attachment=studio.attachments[0].id
            const saved=JSON.stringify(doc(pid))
            const messages=studio.messages.length
            verify(!studio.send("把当前项目移至最近删除"))
            verify(studio.error.includes("附加素材"))
            wait(300)
            compare(JSON.stringify(doc(pid)),saved)
            compare(studio.messages.length,messages)
            compare(studio.attachments[0].id,attachment)
            verify(!studio.jobs.some(j=>j.projectId===pid))
            studio.removeAttachment(attachment)
            studio.clearError()
            console.info("PROJECT_ATTACHMENT_EXPLICIT_SCOPE_NO_WRITE",true)
        }
        function test_ambiguousRestoreDoesNotChooseAProject() {
            studio.activeConnectionId="local"
            for (const titles of [["秋日","项目秋日"],["同名草稿","同名草稿"]]) {
                let ids=[]
                for(const title of titles) {
                    studio.newProject(title);const target=studio.project.id
                    verify(studio.addCaption(title,0));studio.perform("trashProject",{projectId:target})
                    verify(!!doc(target).trashedAt);ids.push(target)
                }
                studio.newProject("歧义测试");const pid=studio.project.id
                const before=ids.map(x=>JSON.stringify(doc(x))),current=JSON.stringify(doc(pid))
                const n=studio.messages.filter(m=>m.role==="assistant").length
                verify(studio.send("从最近删除恢复"+titles[1]));waitReply(pid,n)
                compare(ids.map(x=>JSON.stringify(doc(x))).join("|"),before.join("|"));compare(JSON.stringify(doc(pid)),current)
                verify(studio.jobs.some(j=>j.projectId===pid&&j.status==="failed"))
            }
            console.info("AMBIGUOUS_PROJECTS_UNTOUCHED",true)
        }
        function test_committedAndUnconfirmedSteps() {
            studio.activeConnectionId="local"
            for (const mode of ["oldAck","rewindIndex","laterRestore","cancel"]) {
                studio.newProject("收据"+mode);const pid=studio.project.id
                verify(studio.addCaption("不动时间线",0));const before=doc(pid)
                inspectorFixture.armProjectBoundary(pid,mode)
                verify(studio.send("把当前项目移至最近删除"))
                tryVerify(()=>inspectorFixture.didInjectProjectBoundary(),12000,mode)
                tryVerify(()=>!studio.busy,12000,mode)
                const job=studio.jobs.find(j=>j.projectId===pid),saved=doc(pid)
                compare(JSON.stringify(saved.clips),JSON.stringify(before.clips));compare(saved.name,before.name)
                if (mode==="oldAck") {compare(job.status,"failed");verify(String(job.error).includes("无法核验"));verify(!saved.trashedAt);compare(saved.revision,before.revision)}
                if (mode==="rewindIndex") {compare(job.status,"completed");verify(!!saved.trashedAt);compare(saved.revision,before.revision+1)}
                if (mode==="laterRestore") {compare(job.status,"failed");verify(String(job.error).includes("随后发生变更"));verify(!saved.trashedAt);compare(saved.revision,before.revision+2)}
                if (mode==="cancel") {compare(job.status,"cancelled");verify(String(job.phase).includes("操作已保存"));verify(!!saved.trashedAt);compare(saved.revision,before.revision+1)}
                console.info("PROJECT_RECEIPT_BOUNDARY",mode)
            }
        }
        function test_queuedRestoreCannotRetargetSameName() {
            studio.activeConnectionId="local"
            studio.newProject("纸月");const first=studio.project.id
            studio.perform("trashProject",{projectId:first})
            studio.newProject("纸月");const replacement=studio.project.id
            studio.newProject("排队请求");const origin=studio.project.id
            verify(studio.send("怎么删除第3个视频？"))
            const prompt="从最近删除恢复纸月"
            verify(studio.send(prompt))
            verify(studio.messages.some(m=>m.role==="user"&&m.text===prompt&&m.status==="queued"),"must really be queued")
            // These synchronous manual actions replace the uniquely trashed project before dispatch.
            studio.perform("restoreProject",{projectId:first});studio.perform("trashProject",{projectId:replacement})
            verify(!doc(first).trashedAt && !!doc(replacement).trashedAt)
            const a=JSON.stringify(doc(first)),b=JSON.stringify(doc(replacement)),c=JSON.stringify(doc(origin))
            tryVerify(()=>studio.jobs.some(j=>j.projectId===origin&&j.status==="failed"&&String(j.error).includes("项目目标")),14000)
            compare(JSON.stringify(doc(first)),a);compare(JSON.stringify(doc(replacement)),b);compare(JSON.stringify(doc(origin)),c)
            verify(!studio.messages.some(m=>m.role==="assistant"&&String(m.text).includes("已恢复指定项目")))
            console.info("QUEUED_SAME_NAME_REPLACEMENT_NO_WRITE",true)
        }
        function test_queueUnchangedOrOriginEdited() {
            studio.activeConnectionId="local"
            for(const mode of ["unchanged","originEdit"]) {
                const name="排队目标"+mode
                studio.newProject(name);const target=studio.project.id
                studio.perform("trashProject",{projectId:target});verify(!!doc(target).trashedAt)
                const rev=doc(target).revision
                studio.newProject("发起者"+mode);const origin=studio.project.id
                verify(studio.send("怎么删除第3个视频？"))
                const prompt="从最近删除恢复"+name
                verify(studio.send(prompt))
                const msg=studio.messages.find(m=>m.role==="user"&&m.text===prompt)
                verify(msg&&msg.status==="queued")
                if (mode==="originEdit") verify(studio.addCaption("后来加入",0))
                const original=JSON.stringify(doc(origin))
                tryVerify(()=>studio.jobs.some(j=>j.messageId===msg.id&&["failed","completed"].includes(j.status)),14000)
                const job=studio.jobs.find(j=>j.messageId===msg.id)
                compare(job.status,mode==="unchanged"?"completed":"failed")
                compare(!!doc(target).trashedAt,mode==="originEdit")
                compare(doc(target).revision,rev+(mode==="unchanged"?1:0))
                compare(JSON.stringify(doc(origin)),original)
                if (mode==="unchanged") verify(studio.messages.some(m=>m.role==="assistant"&&m.text.includes("已恢复指定项目")))
                console.info("BOUND_QUEUED_PROJECT",mode)
            }
        }
        function test_sendTimeTargetMayNotAppearLater() {
            studio.activeConnectionId="local"
            studio.newProject("尚在库中");const other=studio.project.id
            studio.newProject("发起位置");const pid=studio.project.id
            verify(studio.send("从最近删除恢复尚在库中"))
            studio.perform("trashProject",{projectId:other});verify(!!doc(other).trashedAt)
            const before=JSON.stringify(doc(other))
            tryVerify(()=>studio.jobs.some(j=>j.projectId===pid&&j.status==="failed"),12000)
            compare(JSON.stringify(doc(other)),before);verify(!studio.jobs.some(j=>j.projectId===pid&&j.status==="completed"))
            console.info("NO_TARGET_AT_SEND_NO_LATE_GRANT",true)
        }
        function test_revisionChangedAtPlanOrExecute() {
            for (const stage of ["plan","execute"]) {
                studio.activeConnectionId="local";studio.newProject("版本竞争");const pid=studio.project.id
                verify(studio.addCaption("保留",0));const clips=JSON.stringify(doc(pid).clips)
                const n=studio.messages.filter(m=>m.role==="assistant").length
                inspectorFixture.changeTargetRevisionOn(pid,stage)
                verify(studio.send("把当前项目移至最近删除"));tryVerify(()=>inspectorFixture.didChangeTargetRevision(),10000)
                waitReply(pid,n);verify(!doc(pid).trashedAt);compare(JSON.stringify(doc(pid).clips),clips)
                verify(studio.jobs.some(j=>j.projectId===pid&&j.status==="failed"))
                console.info("LATE_PROJECT_REVISION_NO_WRITE",stage)
            }
        }
        function test_trashRestoreNeverTouchesSelectedClip() {
            studio.activeConnectionId = "local"
            studio.newProject("冬日"); const a = studio.project.id
            verify(studio.addCaption("保留字幕A",0))
            const aClips = JSON.stringify(doc(a).clips), aRevision=doc(a).revision
            function completedOnce(pid) {
                const jobs=studio.jobs.filter(j=>j.projectId===pid)
                compare(jobs.length,1);compare(jobs[0].status,"completed",JSON.stringify([jobs[0].name,jobs[0].phase,jobs[0].error]));verify(!jobs[0].outputPath)
            }
            verify(studio.send("把当前项目移至最近删除"))
            tryVerify(() => !!doc(a).trashedAt || studio.jobs.some(j => j.projectId===a && (j.status === "failed" || j.status === "completed")), 12000)
            verify(!!doc(a).trashedAt, "项目A应进入最近删除: "+JSON.stringify(studio.jobs.map(j=>[j.status,j.error,j.phase]))+" "+JSON.stringify(studio.messages.map(m=>[m.role,m.text])))
            tryVerify(() => !studio.busy, 10000)
            compare(JSON.stringify(doc(a).clips), aClips)
            completedOnce(a);compare(doc(a).name,"冬日");compare(doc(a).revision,aRevision+1)
            studio.goHome(); studio.newProject("春天"); const b = studio.project.id
            verify(studio.addCaption("保留字幕B",0))
            const bClips = JSON.stringify(doc(b).clips), bRevision=doc(b).revision
            verify(studio.send("从最近删除恢复冬日"))
            tryVerify(() => !doc(a).trashedAt || studio.jobs.some(j => j.projectId===b&&(j.status==="failed"||j.status==="completed")),12000)
            verify(!doc(a).trashedAt,"从B仅恢复准确命中的A: "+JSON.stringify(studio.jobs.map(j=>[j.status,j.error,j.phase])))
            tryVerify(() => !studio.busy, 10000)
            compare(JSON.stringify(doc(a).clips), aClips)
            compare(JSON.stringify(doc(b).clips), bClips)
            completedOnce(b);compare(doc(b).name,"春天");compare(doc(b).revision,bRevision)
            compare(doc(a).name,"冬日");compare(doc(a).revision,aRevision+2)
            studio.goHome(); studio.openProject(a)
            compare(JSON.stringify(doc(a).clips), aClips)
            console.info("WINDOWS_LOCAL_PROJECT_ROUND_TRIP_SAFE", true)
        }
    }
}
