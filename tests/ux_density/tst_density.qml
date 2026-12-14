import QtQuick
import QtQuick.Controls.Basic
import QtTest
import "../../ui" as Ant

Item {
    QtObject {
        id:updateFixture
        property string version:"fixture"
        property string state:"error"
        property string latestVersion:""
        property string error:"合成更新诊断 "+("abc".repeat(1100))
        property string packageSize:"20 MB"
        property string transferSize:""
        property real progress:0
        function check(){}
        function download(){}
        function cancelDownload(){}
        function openDownloads(){}
    }
    Ant.Main { id: app; width:950; height:640; visible:true }
    TestCase {
        name:"DenseInspectorAndText"
        when:windowShown
        property string firstVideo:""
        property string secondVideo:""
        property string firstCaption:""
        property string secondCaption:""
        Component { id:sink; Ant.AntTextArea { visible:false } }
        Component {
            id: extremes
            Ant.InspectorNumber {
                x:20;y:140;width:implicitWidth;height:implicitHeight
                property real actual: 86400
                minimum:0;maximum:86400;decimals:3;increment:.001;suffix:"s"
                amount:actual;label:"极端时长"
                onEdited:n=>actual=n
            }
        }
        function visual(base,name){
            if(base.objectName===name)return base
            for(const c of (base.children||[])){const found=visual(c,name);if(found)return found}
            return null
        }
        function item(name,base=app.contentItem){
            const find=()=>findChild(base,name)
            tryVerify(()=>!!find(),7000,name)
            return find()
        }
        function clip(id){return studio.project.clips.find(c=>c.id===id)}
        function select(id){
            studio.selectedClipId=id
            const editor=item("editingWorkspace")
            editor.showToolPane("inspector",true)
            tryCompare(item("inspectorPane"),"visible",true)
            tryCompare(studio,"selectedClipId",id)
            const scroll=item("inspectorScroll")
            scroll.contentItem.contentY=0
            waitForPolish(app.contentItem)
        }
        function size(w,h){
            app.width=w;app.height=h
            tryVerify(()=>app.contentItem.width===w&&app.contentItem.height===h)
            waitForPolish(app.contentItem)
        }
        function cap(name){if(captureDirectory)grabImage(app.contentItem).save(captureDirectory+"/"+name+".png")}
        function reveal(control,scroll=item("inspectorScroll")){
            const y=control.mapToItem(scroll.contentItem.contentItem,0,0).y
            if (control.mapToItem(scroll,0,0).y+control.height>scroll.height ||
                    control.mapToItem(scroll,0,0).y<0) {
                scroll.contentItem.contentY=Math.max(0,Math.min(scroll.contentHeight-scroll.availableHeight,y-8))
            }
            waitForPolish(app.contentItem)
            tryVerify(()=>{const p=control.mapToItem(scroll,0,0);return p.y>=-1&&p.y+control.height<=scroll.height+1},5000,control.objectName+" visible in scroll")
        }
        function assertSpin(field){
            tryVerify(()=>field.width>=Ant.Theme.numericFieldMinimum&&field.height>=32&&field.visible)
            const up=field.up.indicator,down=field.down.indicator
            verify(up.width>=32&&up.height>=32&&down.width>=32&&down.height>=32,field.objectName+" full hit regions")
            verify(down.x+down.width<=up.x+1&&up.x+up.width<=field.width+1)
            verify(field.contentItem.width>=32&&field.contentItem.x+field.contentItem.width<=down.x+1)
            const view=item("inspectorScroll")
            const pos=field.mapToItem(view,0,0)
            verify(pos.x>=-1&&pos.x+field.width<=view.width+1,field.objectName+" horizontal containment")
            console.info("DENSITY_SPIN",field.objectName,field.width,field.height,up.width,up.height,field.contentItem.width,pos.x,view.width)
        }
        function openMenu(input,view,forceOverlay=false){
            const menu=item("textActionsMenu",input)
            verify(menu.popupType===Popup.Native,"production native text menu")
            if(forceOverlay)menu.popupType=Popup.Item
            mouseClick(view,Math.min(view.width-4,12),Math.min(view.height-4,12),Qt.RightButton)
            tryCompare(menu,"opened",true)
            waitForPolish(menu.contentItem)
            return menu
        }
        function clickMenu(menu,name){
            const action=Array.from({length:menu.count},(_,i)=>menu.itemAt(i)).find(x=>x.objectName===name)
            verify(action&&action.enabled,name)
            mouseClick(action)
            tryCompare(menu,"visible",false)
        }
        function copyAll(input,view,expected){
            let menu=openMenu(input,view)
            clickMenu(menu,"selectTextAction")
            compare(input.selectedText,expected)
            menu=openMenu(input,view)
            clickMenu(menu,"copyTextAction")
            const clipboard=createTemporaryObject(sink,app.contentItem)
            clipboard.paste()
            compare(clipboard.text,expected)
        }
        function init(){
            size(950,640)
            Ant.Theme.mode="light"
            studio.newProject("密度与文字合成验收")
            studio.importUrls([fixtureFiles[0],fixtureFiles[1]])
            tryVerify(()=>studio.project.clips.filter(c=>c.track==="video").length===2,15000)
            const videos=studio.project.clips.filter(c=>c.track==="video").sort((a,b)=>a.startMs-b.startMs)
            firstVideo=videos[0].id;secondVideo=videos[1].id
            studio.perform("subtitle",{text:"短字幕甲",startMs:0,durationMs:1000})
            studio.perform("subtitle",{text:"短字幕乙",startMs:1200,durationMs:1000})
            firstCaption=studio.project.clips.find(c=>c.text==="短字幕甲").id
            secondCaption=studio.project.clips.find(c=>c.text==="短字幕乙").id
            app.requestActivate();waitForPolish(app.contentItem)
        }
        function cleanup(){app.dismissNotice();studio.goHome();Ant.Theme.mode="system"}
        function test_modalControlsAndDeferredDiagnostics(){
            const notice=app.notification
            app.updateService=updateFixture
            const before=JSON.stringify(studio.project.clips)
            const info="合成普通通知".repeat(50)
            app.showNotice(info,"info",400)
            tryCompare(notice,"visible",true)
            app.showSettings()
            const dialog=item("applicationSettings",app)
            tryCompare(dialog,"opened",true)
            tryCompare(notice,"suspended",true)
            tryCompare(notice,"visible",false)
            wait(500)
            verify(notice.presented&&notice.message===info,"暂停时不丢通知")
            const dark=visual(dialog.contentItem,"appearance-dark"),system=visual(dialog.contentItem,"appearance-system")
            verify(dark&&system)
            mouseClick(dark);tryCompare(Ant.Theme,"mode","dark")
            mouseClick(system);tryCompare(Ant.Theme,"mode","system")
            cap("settings-modal-no-toast-overlap")
            mouseClick(dialog.standardButton(Dialog.Close))
            tryCompare(dialog,"visible",false)
            tryCompare(notice,"visible",true)
            compare(notice.message,info)
            tryCompare(notice,"visible",false,3000)
            // Error diagnostics also retain their complete copyable value while
            // the modal owns necessary controls; later generic info can't replace it.
            app.showSettings();tryCompare(dialog,"opened",true)
            const diagnostic="合成错误 https://example.invalid/"+("ab".repeat(400))
            app.showNotice(diagnostic,"error",12000)
            verify(notice.presented&&!notice.visible)
            app.showNotice("后到普通反馈","info",200)
            compare(notice.message,diagnostic)
            mouseClick(dark);tryCompare(Ant.Theme,"mode","dark")
            mouseClick(dialog.standardButton(Dialog.Close));tryCompare(dialog,"visible",false)
            tryCompare(notice,"visible",true)
            const textView=item("notificationText",notice)
            copyAll(textView.textView,textView,diagnostic)
            app.dismissNotice()
            app.updateService=null
            Ant.Theme.mode="light"
            // Actual export management popup with retained ordinary notification.
            studio.perform("addExportSegment",{inMs:0,outMs:500})
            studio.perform("addExportSegment",{inMs:500,outMs:1000})
            tryVerify(()=>studio.project.exportSegments.length===2)
            tryVerify(()=>!media.preparingTimeline&&media.durationMs>0,10000)
            const exportAction=item("exportAction")
            app.showNotice(info,"info",10000)
            mouseClick(exportAction)
            const menu=exportAction.segmentsMenu
            tryCompare(menu,"opened",true)
            waitForPolish(menu.contentItem)
            const manage=Array.from({length:menu.count},(_,i)=>menu.itemAt(i)).find(x=>x.text.startsWith("管理导出片段"))
            verify(manage&&manage.enabled)
            mouseClick(manage)
            const segments=item("exportSegmentsDialog",app)
            tryCompare(segments,"opened",true)
            verify(notice.suspended&&!notice.visible&&notice.presented)
            const clear=item("clearExportSegmentsAction",segments)
            mouseClick(clear)
            tryVerify(()=>!(studio.project.exportSegments||[]).length)
            compare(JSON.stringify(studio.project.clips),before)
            mouseClick(segments.standardButton(Dialog.Close));tryCompare(segments,"visible",false)
            tryCompare(notice,"visible",true)
            const player=item("playerFullscreen")
            const playerOverlay=item("fullscreenPreview")
            waitForPolish(app.contentItem)
            mouseClick(player);tryCompare(playerOverlay,"visible",true)
            tryVerify(()=>notice.suspended&&!notice.visible&&notice.presented)
            keyClick(Qt.Key_Escape);tryCompare(playerOverlay,"visible",false)
            tryCompare(notice,"visible",true)
            app.dismissNotice()
            console.info("DENSITY_MODAL_NOTICE_PAUSE_RESUME",true)
        }
        function test_numberControlsAtThreeWidths(){
            select(firstVideo)
            for(const [w,h,mode] of [[950,640,"light"],[1100,700,"dark"],[1370,850,"light"]]){
                size(w,h);Ant.Theme.mode=mode;select(firstVideo)
                for(const name of ["positionX","positionY","rotation","scaleXNumber"]){
                    const field=item(name)
                    assertSpin(field)
                }
                const rotate=item("rotation")
                reveal(rotate)
                const previous=clip(firstVideo).rotation||0
                // Top/bottom edge hits exercise full-size native SpinBox indicators.
                mouseClick(rotate.up.indicator,17,2)
                tryVerify(()=>clip(firstVideo).rotation===previous+1)
                mouseClick(rotate.down.indicator,17,rotate.down.indicator.height-2)
                tryVerify(()=>clip(firstVideo).rotation===previous)
                const value=rotate.contentItem
                mouseClick(value)
                value.forceActiveFocus();tryCompare(value,"activeFocus",true);value.selectAll()
                const typed=Math.abs(previous+12.34)<.001?12.34:-12.34
                inspectorFixture.enterText(value,String(typed))
                compare(value.text,String(typed))
                compare(clip(firstVideo).rotation||0,previous)
                inspectorFixture.confirm(value)
                console.info("DENSITY_NUMBER_RETURN",value.text,rotate.value,clip(firstVideo).rotation,studio.error,value.activeFocus)
                tryVerify(()=>Math.abs(clip(firstVideo).rotation-typed)<.001)
                studio.undo();tryVerify(()=>Math.abs((clip(firstVideo).rotation||0)-previous)<.001)
                studio.redo();tryVerify(()=>Math.abs(clip(firstVideo).rotation-typed)<.001)
                const untouched=clip(secondVideo).rotation||0
                select(secondVideo);compare(clip(secondVideo).rotation||0,untouched)
                cap("number-layout-"+w+"-"+mode)
            }
            for(const [w,h] of [[1370,850],[1100,700],[950,640]]){
                size(w,h);select(firstCaption)
                for(const name of ["captionFontSize","captionOutlineWidth","captionBackplateOpacity","caption-startMs","caption-durationMs"]) {
                    const field=item(name)
                    if(field.visible)assertSpin(field)
                }
                const view=item("inspectorScroll")
                for(const name of ["captionBold","captionBackplate","captionCustomColor"]){
                    const button=item(name),p=button.mapToItem(view,0,0)
                    verify(button.width>=32&&button.height>=32&&p.x>=-1&&p.x+button.width<=view.width+1,name)
                }
            }
            const max=createTemporaryObject(extremes,app.contentItem)
            waitForPolish(app.contentItem)
            const widthAtEnd=max.width
            compare(max.contentItem.text,"86400.000")
            verify(max.contentItem.contentWidth+max.contentItem.rightPadding<=max.contentItem.width+1)
            mouseClick(max.up.indicator)
            compare(max.actual,86400)
            const maxInput=max.contentItem
            mouseClick(maxInput);maxInput.forceActiveFocus();tryCompare(maxInput,"activeFocus",true);maxInput.selectAll()
            inspectorFixture.enterText(maxInput,"0.000")
            inspectorFixture.confirm(maxInput)
            tryCompare(max,"actual",0)
            compare(max.width,widthAtEnd)
            mouseClick(max.down.indicator)
            compare(max.actual,0)
            max.visible=false
            console.info("DENSITY_NUMBER_UNDO_SCOPE",true,widthAtEnd)
        }
        function test_composingAcrossCaptionSelection(){
            select(firstCaption)
            const v=item("captionInputScroll"),input=item("captionInlineText")
            mouseClick(v,12,12);input.forceActiveFocus();tryCompare(input,"activeFocus",true)
            input.selectAll();inspectorFixture.enterText(input,"已完成的甲")
            inspectorFixture.journeyPreedit(input,"未提交的组合文字")
            tryCompare(input,"inputMethodComposing",true)
            compare(input.text,"已完成的甲")
            // Switch by the actual timeline clip, with a live synthetic preedit.
            const target=item("timelineClip-"+secondCaption)
            mouseClick(target,Math.min(12,target.width/2),target.height/2)
            tryCompare(studio,"selectedClipId",secondCaption)
            tryCompare(input,"text","短字幕乙")
            tryVerify(()=>clip(firstCaption).text==="已完成的甲",8000,"已完成甲不可丢失")
            compare(clip(secondCaption).text,"短字幕乙")
            console.info("DENSITY_COMPOSITION_SWITCH",input.inputMethodComposing, input.text)
            tryCompare(input,"inputMethodComposing",false)
            mouseClick(v,12,12);input.forceActiveFocus();tryCompare(input,"activeFocus",true)
            input.selectAll();inspectorFixture.enterText(input,"乙的正式文字")
            inspectorFixture.confirm(input,Qt.ControlModifier)
            tryVerify(()=>clip(secondCaption).text==="乙的正式文字")
            compare(clip(firstCaption).text,"已完成的甲")
            // Close and reopen a different project while composing. The last
            // completed text belongs to B's caption in the old project only.
            mouseClick(v,12,12);input.forceActiveFocus();tryCompare(input,"activeFocus",true)
            input.selectAll();inspectorFixture.enterText(input,"乙已完成")
            inspectorFixture.journeyPreedit(input,"未完成")
            tryCompare(input,"inputMethodComposing",true)
            const oldId=studio.project.id
            studio.goHome()
            studio.newProject("另一个合成项目")
            studio.importUrls([fixtureFiles[0]])
            tryVerify(()=>studio.project.clips.length===1,15000)
            studio.perform("subtitle",{text:"新项目原始字幕",startMs:0,durationMs:1000})
            const other=studio.project.clips.find(c=>c.track==="subtitle").id
            select(other)
            tryCompare(item("captionInlineText"),"text","新项目原始字幕")
            tryVerify(()=>inspectorFixture.journeySavedProject(oldId).clips.find(c=>c.id===secondCaption).text==="乙已完成",8000)
            compare(clip(other).text,"新项目原始字幕")
            console.info("DENSITY_COMPOSITION_PROJECT_SCOPE",true)
        }
        function test_longCaptionScrollAndContext(){
            select(firstCaption)
            const v=item("captionInputScroll"),input=item("captionInlineText"),font=item("captionFontSize"),outer=item("inspectorScroll")
            const longText="中文长字幕".repeat(600)+"\nhttps://example.invalid/"+"a".repeat(2000)
            input.forceActiveFocus();input.selectAll();inspectorFixture.enterText(input,longText)
            tryCompare(input,"text",longText)
            tryVerify(()=>v.height<=Ant.Theme.captionInputMaximum+1&&v.contentHeight>v.height)
            tryVerify(()=>v.contentY>0)
            tryVerify(()=>{const p=font.mapToItem(outer,0,0);return p.y>=0&&p.y+font.height<=outer.height+1})
            inspectorFixture.confirm(input,Qt.ControlModifier)
            tryVerify(()=>clip(firstCaption).text===longText,8000,"完整长字幕写入")
            compare(clip(secondCaption).text,"短字幕乙")
            console.info("DENSITY_LONG_CAPTION",longText.length,v.height,v.contentHeight,outer.height,font.mapToItem(outer,0,0).y)
            cap("long-caption-950-light")
            // At the bottom of the internal text scroll, wheel should not leak
            // into the outer inspector and hide the available controls.
            v.contentItem.contentY=Math.max(0,v.contentHeight-v.availableHeight)
            const oldOuter=outer.contentItem.contentY
            mouseWheel(v,12,12,0,-120,Qt.NoButton,Qt.NoModifier)
            wait(120)
            compare(outer.contentItem.contentY,oldOuter)
            // Native-request focus in offscreen cannot establish real OS menu focus.
            // Separately exercise the actual Qt in-window fallback ESC path.
            const topMenu=openMenu(input,v,true)
            keyClick(Qt.Key_Escape)
            tryCompare(topMenu,"visible",false)
            tryCompare(input,"activeFocus",true)
            topMenu.popupType=Popup.Native
            verify(studio.selectedClipId===firstCaption)
            copyAll(input,v,longText)
            verify(studio.selectedClipId===firstCaption)
            cap("long-caption-selected-950")
            for(const [w,h,mode] of [[1100,700,"dark"],[1370,850,"dark"],[950,640,"light"]]){
                size(w,h);Ant.Theme.mode=mode;select(firstCaption)
                tryVerify(()=>v.visible&&input.visible)
                tryVerify(()=>v.height<=Ant.Theme.captionInputMaximum+1&&v.contentHeight>v.height)
                compare(input.text,longText)
                cap("long-caption-"+w+"-"+mode)
            }
            // Standard text editing undo must remain local; Ctrl+Z must not roll
            // back another timeline operation while the text owns focus.
            app.requestActivate(); waitForPolish(app.contentItem)
            mouseClick(v,12,12)
            input.forceActiveFocus();tryCompare(input,"activeFocus",true);input.selectAll()
            const timelineBeforeTextKeys=JSON.stringify(studio.project.clips)
            inspectorFixture.enterText(input,"临时文字")
            compare(input.text,"临时文字")
            tryCompare(input,"canUndo",true)
            const undoKey=inspectorFixture.journeyStandardTextKey(input,false)
            tryCompare(input,"text",longText)
            tryCompare(input,"canRedo",true)
            const redoKey=inspectorFixture.journeyStandardTextKey(input,true)
            tryCompare(input,"text","临时文字")
            compare(JSON.stringify(studio.project.clips),timelineBeforeTextKeys,"文本快捷键不能触发时间线撤销")
            inspectorFixture.confirm(input,Qt.ControlModifier)
            tryVerify(()=>clip(firstCaption).text==="临时文字",8000)
            // Synthetic composed event; do not assert genuine platform IME.
            inspectorFixture.journeyPreedit(input,"组合中")
            tryCompare(input,"inputMethodComposing",true)
            const before=clip(firstCaption).text
            inspectorFixture.confirm(input,Qt.ControlModifier)
            keyClick(Qt.Key_Escape)
            compare(studio.selectedClipId,firstCaption)
            compare(clip(firstCaption).text,before)
            inspectorFixture.journeyPreedit(input,"")
            tryCompare(input,"inputMethodComposing",false)
            input.selectAll();inspectorFixture.enterText(input,"已提交中文")
            // Immediate selection change before the debounce fires saves A only.
            select(secondCaption)
            tryVerify(()=>clip(firstCaption).text==="已提交中文",8000)
            compare(clip(secondCaption).text,"短字幕乙")
            tryCompare(input,"text","短字幕乙")
            console.info("DENSITY_TEXT_IME_SCOPE_UNDO",true,undoKey,redoKey)
        }
    }
}
