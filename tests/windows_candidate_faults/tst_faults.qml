import QtQuick
import QtTest
import "../../ui" as Ant

Item {
    Ant.Main { id: app; width:1100; height:720; visible:true }
    TestCase {
        name:"MisplannedProject";when:windowShown
        function doc(id) {
            const d=inspectorFixture.journeySavedProject(id)
            // Opening the comparison project is a real user action and updates this access timestamp.
            delete d.openedAt
            return d
        }
        function test_untrustedLocalRepliesCannotChangeProjects() {
            studio.activeConnectionId="local";studio.newProject("对照项目")
            const other=studio.project.id;verify(studio.addCaption("对照",0))
            const baseline=JSON.stringify(doc(other))
            for (const title of ["错对象","多命令","多字段","切换后迟到"]) {
                studio.newProject(title);const pid=studio.project.id
                verify(studio.addCaption("保留",0));const saved=JSON.stringify(doc(pid))
                verify(studio.send("把当前项目移至最近删除"))
                if (title==="切换后迟到") {
                    tryVerify(()=>studio.jobs.some(j=>j.projectId===pid&&j.status==="running"&&String(j.phase||"").includes("整理")),10000)
                    studio.openProject(other);compare(studio.project.id,other)
                }
                tryVerify(()=>studio.jobs.some(j=>j.projectId===pid&&j.status==="failed"),11000)
                const failed=studio.jobs.find(j=>j.projectId===pid&&j.status==="failed")
                verify(String(failed.error).includes("项目目标"), JSON.stringify([title,failed.error]))
                compare(JSON.stringify(doc(pid)),saved);compare(JSON.stringify(doc(other)),baseline)
                verify(!failed.outputPath);verify(!studio.jobs.some(j=>j.projectId===pid&&j.status==="completed"))
                console.info("REFUSED_LOCAL_MANAGEMENT_PLAN",title)
            }
        }
    }
}
