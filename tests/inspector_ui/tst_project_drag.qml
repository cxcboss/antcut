import QtQuick
import QtQuick.Controls.Basic
import QtTest
import "../../ui" as Ant

Item {
    Ant.Main { id: app; width: 1370; height: 850; visible: true }

    TestCase {
        name: "ProjectLibraryDrag"
        when: windowShown

        function lookup(name) {
            return findChild(app.contentItem, name) || findChild(app, name)
        }
        function item(name) {
            tryVerify(() => !!lookup(name), 2000, name)
            return lookup(name)
        }
        function project(name) {
            return studio.projects.find(p => p.name === name)
        }
        function search(text) {
            const field = item("libraryProjectSearch")
            mouseClick(field)
            field.forceActiveFocus()
            field.selectAll()
            inspectorFixture.enterText(field, text)
            compare(field.text, text)
        }
        function row(id) {
            return item("libraryProject-" + id)
        }
        function order(ids) {
            return ids.slice().sort((a, b) =>
                row(a).mapToItem(app.contentItem, 0, 0).y - row(b).mapToItem(app.contentItem, 0, 0).y
            ).join(",")
        }
        function beginDrag(id, x, y) {
            const source = row(id)
            mousePress(source, 92, 25)
            mouseMove(source, 116, 25, 30, Qt.LeftButton)
            mouseMove(source, 126, 25, 30, Qt.LeftButton)
            mouseMove(app.contentItem, x, y, 30, Qt.LeftButton)
            tryCompare(item("libraryDragPreview"), "visible", true)
        }
        function test_denseTimelineScrollAndReturn() {
            const pid = inspectorFixture.createDenseTimeline()
            studio.openProjectFromLibrary(pid)
            tryCompare(studio, "projectId", pid)
            const viewport = item("timelineTrackScroll")
            const pane = item("timelinePane")
            tryVerify(() => !!pane.clipItem("cue-0"))
            verify(!pane.clipItem("cue-599"))
            compare(studio.timelineClips.length, 600)
            viewport.contentX = Math.min(viewport.contentWidth - viewport.width, 1198000 * pane.scale - viewport.width / 2)
            tryVerify(() => !!pane.clipItem("cue-599"))
            verify(!pane.clipItem("cue-0"))
            pane.changeZoom(1)
            tryVerify(() => !!pane.clipItem("cue-0") && !!pane.clipItem("cue-599"))
            studio.goHome()
            tryCompare(studio, "projectId", "")
            verify(studio.projects.some(p => p.id === pid))
        }
        function test_selectedRowsTrashRestoreAndOpen() {
            studio.newProject("多选恢复甲")
            const a=studio.project.id
            studio.newProject("多选恢复乙")
            const b=studio.project.id
            studio.goHome()
            mouseClick(item("libraryNav-全部项目"))
            search("多选恢复")
            mouseClick(row(a),90,24,Qt.LeftButton,Qt.ControlModifier)
            mouseClick(row(b),90,24,Qt.LeftButton,Qt.ControlModifier)
            mouseClick(row(a),90,24,Qt.RightButton)
            const menu=item("libraryProjectOptions-"+a)
            tryCompare(menu,"visible",true)
            verify(menu.selectedSet.has(a) && menu.selectedSet.has(b))
            mouseClick(item("trashSelection"))
            const bothDeleted=()=>studio.projects.filter(p=>(p.id===a || p.id===b) && !!p.trashedAt).length===2
            tryVerify(bothDeleted)
            mouseClick(item("libraryNav-最近删除"))
            mouseClick(item("projectViewToggle"))
            search("多选恢复")
            row(a).forceActiveFocus()
            keyClick(Qt.Key_A,Qt.ControlModifier)
            tryVerify(()=>row(a).selected && row(b).selected)
            mouseClick(row(b),45,25,Qt.RightButton)
            const restore=item("libraryRestoreMenu")
            tryCompare(restore,"visible",true)
            compare(restore.count,1)
            mouseClick(item("restoreSelection"))
            tryVerify(()=>studio.projects.filter(p=>(p.id===a || p.id===b) && !p.trashedAt).length===2)
            mouseClick(item("projectViewToggle"))
            mouseClick(item("libraryNav-全部项目"))
            search("多选恢复")
            mouseClick(row(a),90,24)
            tryCompare(studio,"projectId",a)
            studio.goHome()
        }
        function test_editorJobStatusInLibrary() {
            studio.newProject("剪辑状态验收")
            const pid = studio.project.id
            const jobId = "standalone-editor-job"
            inspectorFixture.setEditJobStatus(jobId, pid, "running")
            try {
                studio.goHome()
                mouseClick(item("libraryNav-全部项目"))
                search("剪辑状态验收")
                tryCompare(item("libraryProjectStatus-" + pid), "text", "处理中")
                mouseClick(item("libraryNav-批量任务"))
                const page = item("sessionBatchList")
                tryCompare(page, "visible", true)
                verify(!page.rows.some(job=>job.id===jobId), "普通剪辑不进入批量任务")
                inspectorFixture.setEditJobStatus(jobId, pid, "failed")
                verify(!page.rows.some(job=>job.id===jobId), "普通剪辑失败后仍不进入批量任务")
                mouseClick(item("libraryNav-全部项目"))
                search("剪辑状态验收")
                tryCompare(item("libraryProjectStatus-" + pid), "text", "失败")
                inspectorFixture.setEditJobStatus(jobId, pid, "completed")
                tryCompare(item("libraryProjectStatus-" + pid), "text", "已完成")
            } finally {
                inspectorFixture.setEditJobStatus(jobId, pid, "")
            }
        }
        function test_assistantToggleAndSwitch() {
            studio.newProject("侧栏开合 A")
            const first = studio.projectId
            const dock = item("assistantDock")
            const button = item("toggleAssistantDock")
            app.requestActivate()
            tryCompare(button, "visible", true)
            waitForPolish(app.contentItem)
            verify(waitForRendering(button))
            if (!dock.enabled) mouseClick(button)
            tryCompare(dock, "reveal", 1)
            const width = dock.width
            mouseClick(button)
            compare(dock.enabled, false)
            mouseClick(button)
            tryCompare(dock, "reveal", 1)
            compare(dock.enabled, true)
            mouseClick(button)
            tryCompare(dock, "visible", false)
            studio.newProject("侧栏开合 B")
            verify(first !== studio.projectId)
            mouseClick(button)
            studio.openProject(first)
            tryCompare(dock, "reveal", 1)
            tryCompare(dock, "width", width)
            studio.goHome()
            tryCompare(item("projectLibrary"), "visible", true)
            compare(dock.visible, false)
        }
        function test_editorModelSettingsAndFastReturn() {
            const library = item("projectLibrary")
            studio.newProject("模型设置与返回验收")
            const pid = studio.project.id
            const settings = item("editorModelSettings")
            tryCompare(settings, "visible", true)
            app.requestActivate()
            waitForPolish(app.contentItem)
            verify(waitForRendering(settings))
            mouseClick(settings)
            tryCompare(item("managementDialog"), "title", "模型设置")
            tryVerify(() => item("addConnection").visible)
            app.closeManager()
            tryCompare(item("managementDialog"), "visible", false)
            mouseClick(item("backToProjectLibrary"))
            tryCompare(library, "visible", true)
            compare(item("projectLibrary"), library)
            mouseClick(item("libraryNav-全部项目"))
            search("模型设置与返回验收")
            verify(row(pid).visible)
        }
        function test_deleteFolderWithProjects() {
            studio.perform("addFolder", {name: "右键删除验收"})
            const folder = studio.folders.find(f => f.name === "右键删除验收").id
            studio.newProject("文件夹内项目一")
            const first = studio.project.id
            studio.perform("moveProject", {projectId: first, folderId: folder})
            studio.newProject("文件夹内项目二")
            const second = studio.project.id
            studio.perform("moveProject", {projectId: second, folderId: folder})
            studio.goHome()
            app.requestActivate()
            const tile = item("libraryFolder-" + folder)
            waitForPolish(app.contentItem)
            waitForRendering(tile)
            mouseClick(tile, 48, 25, Qt.RightButton)
            tryCompare(tile.contextMenu, "opened", true)
            const deleteAction = tile.contextMenu.itemAt(2)
            compare(deleteAction.objectName, "deleteLibraryFolderAction")
            mouseClick(deleteAction)
            const dialog = item("deleteLibraryFolderDialog")
            tryCompare(dialog, "visible", true)
            mouseClick(dialog.standardButton(Dialog.Yes))
            tryVerify(() => !studio.folders.some(f => f.id === folder) && [first, second].every(id =>
                studio.projects.some(project => project.id === id && !!project.trashedAt && !project.folderId)))
            studio.perform("restoreProject", {projectId: first})
            verify(studio.projects.some(project => project.id === first && !project.trashedAt && !project.folderId))
        }
        function test_homeNavigationAndMixedSelection() {
            studio.clearError()
            studio.newProject("同时选择 A")
            const a = studio.project.id
            studio.newProject("同时选择 B")
            const b = studio.project.id
            studio.goHome()
            studio.perform("addFolder", {name: "同时选择文件夹"})
            const folder = studio.folders.find(f => f.name === "同时选择文件夹").id
            app.requestActivate()
            waitForPolish(app.contentItem)
            search("同时选择")
            mouseClick(row(a), 90, 24, Qt.LeftButton, Qt.ControlModifier)
            mouseClick(row(b), 90, 24, Qt.LeftButton, Qt.ControlModifier)
            const tile = item("libraryFolder-" + folder)
            waitForRendering(tile)
            mouseClick(tile, 45, 25, Qt.LeftButton, Qt.ControlModifier)
            tryCompare(item("libraryFolder-" + folder), "selected", true)
            tryCompare(row(a), "selected", true)
            tryCompare(row(b), "selected", true)
            row(a).forceActiveFocus()
            keyClick(Qt.Key_A, Qt.ControlModifier)
            // Select All targets visible projects. Add the folder explicitly
            // before exercising the mixed drag to the assistant.
            tryCompare(tile, "selected", false)
            tryCompare(row(a), "selected", true)
            tryCompare(row(b), "selected", true)
            mouseClick(tile, 45, 25, Qt.LeftButton, Qt.ControlModifier)
            tryCompare(tile, "selected", true)
            const chat = item("projectLibraryChat")
            const target = chat.mapToItem(app.contentItem, chat.width / 2, chat.height / 2)
            beginDrag(a, target.x, target.y)
            mouseRelease(app.contentItem, target.x, target.y)
            tryVerify(() => [a, b].every(id => studio.attachments.some(ref => ref.projectId === id)))
            tryVerify(() => studio.attachments.some(ref => ref.folderId === folder))
            for (const ref of studio.attachments) studio.removeAttachment(ref.id)
            tryCompare(item("libraryDragPreview"), "visible", false)

            mouseClick(row(a), 85, 25, Qt.RightButton)
            const options = item("libraryProjectOptions-" + a)
            tryCompare(options, "visible", true)
            verify(options.selectedSet.has(a) && options.selectedSet.has(b))
            keyClick(Qt.Key_Escape)
            tryCompare(options, "visible", false)

            const draft = item("assistantDraft")
            draft.forceActiveFocus()
            draft.text = "请用@儿童"
            draft.cursorPosition = draft.length
            tryCompare(item("assistantStyleMentions"), "visible", true)
            keyClick(Qt.Key_Return)
            verify(draft.text.includes("@「儿童手工」"))
            draft.clear()

            mouseClick(item("libraryNav-导出"))
            tryVerify(() => item("libraryExports").visible)
            verify(item("chooseExportDirectory").visible)
            mouseClick(item("assistantModelSettings"))
            tryCompare(item("managementDialog"), "title", "模型设置")
            tryVerify(() => item("addConnection").visible)
            keyClick(Qt.Key_Escape)
            mouseClick(item("libraryNav-全部项目"))
        }
        function test_dragBeyondTheViewport() {
            studio.clearError()
            const ids = []
            for (let index = 0; index < 20; index++) {
                studio.newProject("库长列表 " + String(index).padStart(2, "0"))
                ids.push(studio.project.id)
            }
            studio.goHome()
            app.requestActivate()
            waitForPolish(app.contentItem)
            search("库长列表")
            studio.perform("setProjectSort", {mode: "name"})
            const view = item("libraryProjectList")
            tryCompare(view, "count", 20)
            view.positionViewAtBeginning()
            tryVerify(() => !!lookup("libraryProject-" + ids[0]))
            const bottom = view.mapToItem(app.contentItem, 94, view.height - 6)
            beginDrag(ids[0], bottom.x, bottom.y)
            const bottomContentY = view.originY + view.contentHeight - view.height
            tryVerify(() => Math.abs(view.contentY - bottomContentY) < 2, 4800, "拖到下边缘应滚至底部")
            tryCompare(item("libraryDragPreview"), "dragging", true)
            mouseRelease(app.contentItem, bottom.x, bottom.y)
            tryVerify(() => studio.manualProjectOrder.indexOf(ids[0]) > studio.manualProjectOrder.indexOf(ids[19]))
            tryCompare(item("libraryDragPreview"), "visible", false)
        }
        function test_reorderCancelAndDropTargets() {
            studio.clearError()
            studio.newProject("库拖拽 A")
            const a = studio.project.id
            studio.newProject("库拖拽 B")
            const b = studio.project.id
            studio.newProject("库拖拽 C")
            const c = studio.project.id
            studio.goHome()
            studio.perform("addFolder", {name: "库拖拽文件夹"})
            const folderId = studio.folders.find(f => f.name === "库拖拽文件夹").id
            const ids = [a, b, c]

            app.requestActivate()
            waitForPolish(app.contentItem)
            search("库拖拽")
            mouseClick(item("librarySort"))
            tryVerify(() => !!item("librarySort-name").Window.window, 2000)
            mouseClick(item("librarySort-name"))
            tryVerify(() => order(ids) === [a, b, c].join(","))
            const original = project("库拖拽 C").updatedAt
            const at = row(a).mapToItem(app.contentItem, 92, 10)

            beginDrag(c, at.x, at.y)
            tryCompare(item("libraryInsertionMarker"), "visible", true)
            keyClick(Qt.Key_Escape)
            mouseRelease(app.contentItem, at.x, at.y)
            tryCompare(item("libraryDragPreview"), "visible", false)
            compare(order(ids), [a, b, c].join(","))

            beginDrag(c, at.x, at.y)
            tryCompare(item("libraryInsertionMarker"), "visible", true)
            mouseRelease(app.contentItem, at.x, at.y)
            tryVerify(() => order(ids) === [c, a, b].join(","))
            tryCompare(item("libraryDragPreview"), "visible", false)
            compare(project("库拖拽 C").updatedAt, original)

            studio.openProject(a)
            studio.goHome()
            waitForPolish(app.contentItem)
            search("库拖拽")
            tryVerify(() => order(ids) === [c, a, b].join(","))

            mouseClick(row(a), 90, 24, Qt.LeftButton, Qt.ControlModifier)
            keyClick(Qt.Key_Down, Qt.AltModifier)
            tryVerify(() => order(ids) === [c, b, a].join(","))

            const chat = item("projectLibraryChat")
            const chatAt = chat.mapToItem(app.contentItem, chat.width / 2, chat.height / 2)
            beginDrag(a, chatAt.x, chatAt.y)
            mouseRelease(app.contentItem, chatAt.x, chatAt.y)
            tryVerify(() => studio.attachments.some(ref => ref.kind === "project" && ref.projectId === a))
            compare(order(ids), [c, b, a].join(","))

            const folder = item("libraryFolder-" + folderId)
            const folderAt = folder.mapToItem(app.contentItem, 50, 28)
            mousePress(folder, 48, 27)
            mouseMove(app.contentItem, folderAt.x + 28, folderAt.y, 30, Qt.LeftButton)
            mouseMove(app.contentItem, chatAt.x, chatAt.y, 30, Qt.LeftButton)
            tryCompare(item("libraryDragPreview"), "visible", true)
            mouseRelease(app.contentItem, chatAt.x, chatAt.y)
            tryVerify(() => studio.attachments.some(ref => ref.kind === "folder" && ref.folderId === folderId))
            tryCompare(item("libraryDragPreview"), "visible", false)

            beginDrag(b, folderAt.x, folderAt.y)
            tryCompare(folder, "dropHighlighted", true)
            mouseRelease(app.contentItem, folderAt.x, folderAt.y)
            tryVerify(() => project("库拖拽 B").folderId === folderId)
            tryCompare(item("libraryDragPreview"), "visible", false)
            compare(studio.error, "")
        }
    }
}
