import QtQuick
import QtTest
import "../../ui" as Ant

Item {
    QtObject {
        id: stub
        property string version: "0.3.7"
        property string state: "idle"
        property string latestVersion: ""
        property string error: ""
        property string packageSize: "108 MB"
        property string transferSize: "54 MB / 108 MB"
        property real progress: .5
        property int downloadsOpened: 0
        function check() {
            latestVersion = "0.4.0"
            state = "available"
        }
        function download() { state = "downloading" }
        function cancelDownload() { state = "available" }
        function openDownloads() { downloadsOpened++ }
    }
    Ant.Main { id: app; visible: true; width: 1060; height: 740; updateService: stub }
    TestCase {
        name: "UpdateSettings"
        when: windowShown
        function test_openDiagnosticLogDirectory() {
            const settings = findChild(app, "applicationSettings")
            inspectorFixture.startLogFolderCheck()
            try {
                mouseClick(findChild(app, "appSettingsButton"))
                tryCompare(settings, "visible", true)
                const button = findChild(settings.contentItem, "openLogDirectory")
                verify(!!button && button.visible && button.enabled)
                mouseClick(button)
                tryVerify(() => inspectorFixture.logFolderWasOpened())
            } finally {
                inspectorFixture.stopLogFolderCheck()
                settings.close()
            }
        }
        function test_checkAndDownloadProgress() {
            const settings = findChild(app, "applicationSettings")
            const indicator = findChild(app, "appSettingsButton")
            verify(!!settings && !!indicator)
            compare(indicator.text, "设置")
            app.showSettings()
            tryCompare(settings, "visible", true)
            const check = findChild(settings.contentItem, "checkForUpdates")
            const download = findChild(settings.contentItem, "downloadUpdate")
            const progress = findChild(settings.contentItem, "updateProgress")
            verify(!!check && !!download && !!progress)
            mouseClick(check)
            compare(stub.state, "available")
            compare(indicator.text, "设置 · 有更新")
            tryCompare(download, "visible", true)
            mouseClick(download)
            compare(stub.state, "downloading")
            verify(progress.visible)
            compare(progress.value, .5)
            compare(download.text, "取消下载")
            if (captureDirectory) grabImage(app.contentItem).save(captureDirectory + "/设置-版本更新.png")
            mouseClick(download)
            compare(stub.state, "available")
            verify(!progress.visible)
            stub.state = "downloaded"
            verify(!download.visible)
            settings.close()
        }
    }
}
