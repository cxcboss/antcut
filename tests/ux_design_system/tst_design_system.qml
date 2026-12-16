import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import QtTest
import "../../ui" as Ant

Item {
    QtObject {
        id: updater
        property string version:"fixture"
        property string state:"error"
        property string latestVersion:""
        property string error:"合成故障 https://sample.invalid/"+("abc".repeat(1100))
        property string packageSize:"20 MB"
        property string transferSize:""
        property real progress:0
        property int checks:0
        function check(){checks++}
        function download(){}
        function cancelDownload(){}
        function openDownloads(){}
    }
    Ant.Main { id:app; visible:true; width:950; height:640; updateService:updater }
    TestCase {
        name:"ProductDesignSystem"
        when:windowShown
        property var cornerFixture:null
        Component { id:clipboardSink; Ant.AntField { visible:false } }
        Component {
            id: corners
            Item {
                id: frame
                anchors.fill: parent
                property int activated: -1
                property int outsideClicks: 0
                property alias edgeMenu: menu
                property var points:["tl","tr","bl","br"]
                Repeater {
                    model: frame.points
                    Ant.ActionButton {
                        required property var modelData
                        objectName:"edge-"+modelData
                        width:40;height:32
                        x:modelData.endsWith("r")?frame.width-width-4:4
                        y:modelData.startsWith("b")?frame.height-height-4:4
                        text:modelData
                        onClicked: frame.outsideClicks++
                    }
                }
                Ant.AntMenu {
                    id:menu
                    popupType:Popup.Item
                    Instantiator {
                        model:110
                        onObjectAdded:(index,item)=>menu.insertItem(index,item)
                        onObjectRemoved:(index,item)=>menu.removeItem(item)
                        delegate: Ant.AntMenuItem {
                            required property int index
                            text:"中英日本語한글-"+("SyntheticLongData".repeat(35))+"-"+index
                            shortcutText:"Ctrl+Shift+K"
                            onTriggered:frame.activated=index
                        }
                    }
                }
            }
        }
        Component {
            id: controlFixture
            ColumnLayout {
                width:240
                Ant.ActionButton { objectName:"qaAction"; text:"按钮" }
                Ant.AntField { objectName:"qaField"; text:"000000" }
                Ant.AntCheckBox { objectName:"qaCheck"; text:"选项" }
                Ant.AntSlider { objectName:"qaSlider"; from:0;to:100 }
                Ant.AntComboBox { objectName:"qaCombo"; model:["1","2"] }
                Ant.LabelText { id:digits; objectName:"qaDigits"; font.pixelSize:14;text:"111111" }
                TextMetrics { id:one; objectName:"qaOnes";font:digits.font;text:"111111" }
                TextMetrics { id:eight;objectName:"qaEights";font:digits.font;text:"888888" }
            }
        }
        function item(name,base=app.contentItem){
            const find=()=>findChild(base,name)
            tryVerify(()=>!!find(),8000,name);return find()
        }
        function visualItem(base,name){
            if (base.objectName===name) return base
            for(const child of (base.children||[])){ const got=visualItem(child,name);if(got)return got }
            return null
        }
        function cap(name){if(captureDirectory)grabImage(app.contentItem).save(captureDirectory+"/"+name+".png")}
        function sizeTo(w,h){app.width=w;app.height=h;tryVerify(()=>Math.abs(app.contentItem.width-w)<1&&Math.abs(app.contentItem.height-h)<1,5000);waitForPolish(app.contentItem)}
        function menuBounds(menu) {
            const origin=menu.contentItem.mapToItem(app.contentItem,0,0)
            return origin.x>=0&&origin.y>=0&&origin.x+menu.contentItem.width<=app.width+1&&origin.y+menu.contentItem.height<=app.height+1&&menu.width<=480&&menu.height<=320
        }
        function copyThroughMenu(v,expected){
            const data=v.textView
            verify(data.readOnly&&data.selectByMouse)
            compare(data.text,expected)
            data.forceActiveFocus()
            const menu=item("textActionsMenu",data)
            tryVerify(()=>v.visible&&v.width>0&&v.height>0&&data.width>0,3000)
            waitForPolish(app.contentItem)
            const clickY=Math.max(2,Math.min(v.height*.3,10))
            // Pointer selection behaves like actual text, rather than selecting a list row.
            data.deselect()
            mousePress(v,10,clickY)
            mouseMove(v,Math.min(v.width-12,110),clickY,60,Qt.LeftButton)
            mouseRelease(v,Math.min(v.width-12,110),clickY)
            tryVerify(()=>data.selectedText.length>0,3000,"鼠标选择真实数据文本")
            mouseClick(v,10,clickY,Qt.RightButton)
            tryCompare(menu,"opened",true)
            waitForPolish(menu.contentItem)
            const select=Array.from({length:menu.count},(_,i)=>menu.itemAt(i)).find(x=>x.objectName==="selectTextAction")
            verify(!!select&&select.enabled)
            mouseClick(select)
            tryCompare(menu,"visible",false)
            compare(data.selectedText,expected)
            // Selection may scroll cursor into the last viewport; use the visible viewport.
            mouseClick(v,10,clickY,Qt.RightButton)
            tryCompare(menu,"opened",true)
            waitForPolish(menu.contentItem)
            const copy=Array.from({length:menu.count},(_,i)=>menu.itemAt(i)).find(x=>x.objectName==="copyTextAction")
            verify(!!copy&&copy.enabled)
            mouseClick(copy)
            tryCompare(menu,"visible",false)
            const sink=createTemporaryObject(clipboardSink,app.contentItem)
            sink.paste()
            compare(sink.text,expected)
        }
        function init(){
            sizeTo(950,640)
            studio.newProject("公用控件验收")
            studio.importUrls([fixtureFiles[0]])
            tryVerify(()=>studio.project.clips.length===1,15000)
            tryVerify(()=>media.durationMs>0&&!media.preparingTimeline,12000)
            app.requestActivate()
        }
        function cleanup(){if(cornerFixture)cornerFixture.visible=false;studio.goHome()}
        function test_actualLongStyleMenu(){
            const name="样式-"+("LongMixed日本語한글".repeat(40))
            for(let i=0;i<25;i++) studio.saveStyle({id:"qa-long-style-"+i,name:name+i})
            const trigger=item("assistantStyleStarter")
            verify(waitForRendering(trigger))
            mouseClick(trigger)
            const dialog=item("filmDialog",app)
            tryCompare(dialog,"opened",true)
            const picker=item("filmStyleChoice",dialog)
            tryVerify(()=>picker.count>=25)
            const timeline=item("timelinePane")
            mouseMove(timeline,20,20)
            keyClick(Qt.Key_B)
            verify(!timeline.blade)
            mouseClick(picker)
            const menu=picker.popup
            tryCompare(menu,"visible",true)
            tryVerify(()=>menuBounds(menu))
            tryVerify(()=>menu.contentItem.contentHeight>menu.contentItem.height)
            const index=picker.find(name+"24")
            verify(index>=0)
            menu.contentItem.positionViewAtIndex(index,ListView.Contain)
            tryVerify(()=>!!menu.contentItem.itemAtIndex(index))
            const target=menu.contentItem.itemAtIndex(index)
            tryVerify(()=>{const p=target.mapToItem(menu.contentItem,0,0);return p.y>=0&&p.y+target.height<=menu.contentItem.height+1})
            verify(target.contentItem.truncated)
            cap("after-long-style-menu")
            mouseClick(target)
            tryCompare(menu,"visible",false)
            compare(dialog.choices[picker.currentIndex].id,"qa-long-style-24")
            keyClick(Qt.Key_Escape)
            tryCompare(dialog,"visible",false)
            console.info("DESIGN_REAL_STYLE_MENU",true,picker.count)
        }
        function test_edgeMenusAndHotZones(){
            cornerFixture=createTemporaryObject(corners,app.contentItem)
            const frame=cornerFixture,menu=frame.edgeMenu
            const first=studio.project.clips[0].id
            studio.selectedClipId=first
            tryVerify(()=>menu.count===110)
            waitForPolish(app.contentItem)
            for(const name of ["tl","tr","bl","br"]){
                const anchor=item("edge-"+name,frame)
                anchor.forceActiveFocus()
                tryCompare(anchor,"activeFocus",true)
                menu.popup(anchor,0,anchor.height)
                tryCompare(menu,"opened",true)
                waitForPolish(menu.contentItem)
                tryVerify(()=>menuBounds(menu))
                const entry=menu.itemAt(0),title=item("menuItemTitle",entry),shortcut=item("menuItemShortcut",entry)
                verify(entry.height>=32 && title.width+12<=shortcut.x+1&&title.truncated)
                keyClick(Qt.Key_Escape)
                tryCompare(menu,"visible",false)
                compare(studio.selectedClipId,first)
                tryCompare(anchor,"activeFocus",true)
                console.info("DESIGN_CORNER_MENU",name,menu.width,menu.height)
            }
            const topLeft=item("edge-tl",frame),bottomRight=item("edge-br",frame)
            menu.popup(topLeft,0,topLeft.height)
            tryCompare(menu,"opened",true)
            mouseClick(bottomRight)
            tryCompare(menu,"visible",false)
            compare(frame.outsideClicks,0,"外点不可穿透")
            menu.popup(bottomRight,0,bottomRight.height);tryCompare(menu,"opened",true)
            menu.contentItem.positionViewAtEnd()
            const last=menu.itemAt(109)
            tryVerify(()=>{const p=last.mapToItem(menu.contentItem,0,0);return p.y>=0&&p.y+last.height<=menu.contentItem.height+1})
            mouseClick(last)
            tryCompare(menu,"visible",false)
            compare(frame.activated,109)
            menu.popup(topLeft,0,topLeft.height);tryCompare(menu,"opened",true)
            sizeTo(1100,700);tryCompare(menu,"visible",false)
            frame.visible=false
            const controls=createTemporaryObject(controlFixture,app.contentItem)
            waitForPolish(app.contentItem)
            for(const key of ["qaAction","qaField","qaCheck","qaSlider","qaCombo"]){const c=item(key,controls);verify(c.height>=32&&c.width>=32,key)}
            console.info("DESIGN_TABULAR_WIDTH",item("qaOnes",controls).advanceWidth,item("qaEights",controls).advanceWidth)
            tryVerify(()=>Math.abs(item("qaOnes",controls).advanceWidth-item("qaEights",controls).advanceWidth)<.2,3000,"数字等宽")
        }
        function test_copyableNoticeKeepsToolbarUsable(){
            const message="合成诊断 https://sample.invalid/"+("test".repeat(100))
            const notice=app.notification
            try {
                app.showNotice(message,"error",20000)
                tryCompare(notice,"visible",true)
                const settings=item("editorModelSettings")
                const pos=settings.mapToItem(app.contentItem,0,settings.height)
                const top=notice.mapToItem(app.contentItem,0,0)
                verify(pos.y<=top.y,"通知不遮挡工作台 header")
                copyThroughMenu(item("notificationText",notice),message)
                verify(notice.visible)
                mouseClick(settings)
                const dialog=item("managementDialog")
                tryCompare(dialog,"title","模型设置")
                tryCompare(dialog,"visible",true)
                app.closeManager()
                tryCompare(dialog,"visible",false)
                console.info("DESIGN_NOTICE_HEADER_AND_COPY",true)
            } finally {
                app.dismissNotice()
                app.closeManager()
            }
        }
        function test_longSettingsErrorAndCopy(){
            app.showSettings()
            const dialog=item("applicationSettings",app);tryCompare(dialog,"visible",true)
            const detail=item("updateStatusDetail",dialog)
            tryVerify(()=>detail.height<=88&&detail.contentHeight>detail.height)
            const check=item("checkForUpdates",dialog),close=dialog.standardButton(Dialog.Close)
            tryVerify(()=>check.mapToItem(app.contentItem,0,0).y+check.height<close.mapToItem(app.contentItem,0,0).y)
            tryVerify(()=>!!visualItem(dialog.contentItem,"appearance-light"))
            verify(visualItem(dialog.contentItem,"appearance-light").height>=32)
            cap("after-settings-long-error")
            copyThroughMenu(detail,updater.error)
            verify(dialog.visible)
            mouseClick(check);compare(updater.checks,1)
            dialog.close()
            compare(studio.project.clips.length,1)
            console.info("DESIGN_SETTINGS_FULL_ERROR_AND_ACTION",detail.height,updater.error.length)
        }
        function test_exportCopyAndDark(){
            studio.perform("resize",{width:192,height:108,fps:25})
            studio.exportTo(inspectorFixture.journeyOutput())
            tryVerify(()=>!media.exporting&&studio.exportTasks.some(t=>t.status==="completed"),60000)
            const record=studio.exportTasks.find(t=>t.status==="completed")
            studio.goHome()
            const nav=item("libraryNav-导出")
            mouseClick(nav)
            const detail=item("exportDetail-"+record.id)
            tryVerify(()=>detail.width>=200,3000,"窄窗导出路径独立占一行")
            copyThroughMenu(detail,record.path)
            cap("after-exports")
            Ant.Theme.mode="dark"
            tryCompare(Ant.Theme,"dark",true)
            markDark()
            cap("after-exports-dark")
            Ant.Theme.mode="light"
            console.info("DESIGN_EXPORT_PATH_COPY",true)
        }
        function test_usageRowsAndCopyIsolation(){
            app.showManager("用量统计")
            const dialog=item("managementDialog",app)
            tryCompare(dialog,"visible",true)
            const usage=item("usagePage",dialog),list=item("usageRows",usage)
            tryVerify(()=>!usage.loading,10000)
            const dataRows=Array.from({length:120},(_,i)=>({id:"qa-usage-"+i,
                connectionName:i===0?"长连接-"+("MixedLanguage中文".repeat(90)):i===1?undefined:"本机",
                model:i===0?"模型示例":"@unknown",projectName:i===0?"极端内容测试":undefined,
                operation:"plan",input:0,output:999999999,cached:0,remoteRequests:0,
                cachedFrames:0,ttsCharacters:0,savedInputTokens:0,savedOutputTokens:0,
                createdAt:"2026-12-09T00:00:00Z"}))
            const report=rows=>({rows,metrics:{input:0,output:999999999},coverage:{},total:rows.length,page:0,pages:1})
            usage.report=report([]);tryCompare(list,"count",0)
            usage.report=report(dataRows.slice(0,1));tryCompare(list,"count",1)
            usage.report=report(dataRows);tryCompare(list,"count",120)
            const row=item("usageDetailToggle-qa-usage-0",list)
            row.clicked()
            const detail=item("usageDetail-qa-usage-0",list)
            tryCompare(detail,"visible",true)
            tryVerify(()=>detail.height<=132)
            const expected=detail.text
            verify(expected.includes("模型请求 0"))
            copyThroughMenu(detail,expected)
            compare(usage.expandedRow,"qa-usage-0")
            list.positionViewAtEnd()
            tryVerify(()=>!!list.itemAtIndex(119))
            let rendered=0
            for(let i=0;i<list.count;i++)if(list.itemAtIndex(i))rendered++
            verify(rendered<40)
            cap("usage-zero-large-values")
            dialog.close()
            console.info("DESIGN_USAGE_0_1_120_COPY",true,rendered)
        }
        function markDark(){waitForPolish(app.contentItem);verify(Ant.Theme.dark)}
    }
}
