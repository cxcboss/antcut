import QtQuick
import QtTest
import "../../ui" as Ant

Item {
    Ant.Main { id: app; width: 1100; height: 720; visible: true }
    TestCase {
        name: "CandidateExport"; when: windowShown
        function test_sameDestinationAndReopen() {
            studio.newProject("一次导出")
            const pid = studio.project.id
            studio.importUrls([fixtureFiles[0],fixtureFiles[1]])
            tryVerify(() => studio.project.clips.filter(c => c.track === "video").length === 2, 20000)
            studio.perform("resize", {width: 320, height: 180, fps: 25})
            const output = inspectorFixture.journeyOutput()
            const snapshot = JSON.stringify(studio.project.clips)
            const records = () => studio.exportTasks.filter(r => r.projectId === pid)
            compare(records().length, 0)
            studio.exportTo(output)
            compare(records().length, 1)
            // Immediate repeat, then repeat on an existing completed destination.
            studio.exportTo(output)
            compare(records().length, 1)
            tryVerify(() => records()[0].status === "completed" && !media.exporting, 60000)
            const first = JSON.stringify(records()[0])
            const fingerprint = inspectorFixture.journeyOutputFingerprint()
            verify(fingerprint.sha256.length === 64 && fingerprint.bytes > 1000)
            const identity = records()[0].id
            studio.clearError()
            studio.exportTo(output)
            verify(studio.error.length > 0)
            compare(JSON.stringify(records()[0]), first)
            compare(records().length, 1)
            studio.goHome(); studio.openProject(pid)
            compare(JSON.stringify(studio.project.clips), snapshot)
            compare(records().length, 1); compare(records()[0].id, identity)
            compare(JSON.stringify(inspectorFixture.journeyOutputFingerprint()), JSON.stringify(fingerprint))
            const streams = inspectorFixture.journeyProbeOutput().streams
            verify(streams.some(s => s.codec_type === "video" && s.width === 320 && s.height === 180))
            verify(streams.some(s => s.codec_type === "audio"))
            console.info("ONE_EXPORT_JOB_AFTER_RETRY_AND_REOPEN", true)
        }
    }
}
