"""Offline semantic guard: use real Mac helper or Windows clipCommands harness. No network or keys."""
import json, subprocess, sys
def run(exe):
    seed=[dict(id='v'+str(i),track='video',startMs=i*2000,durationMs=2000,inMs=0,assetId='A' if i==1 else 'B')for i in range(4)]
    cases=[]
    def add(q, want=None, selection='v0', **kw): cases.append((q,want,selection,kw))
    add('删除第2个视频','v1')
    add('把倒数第二段视频静音','v2')
    add('把最后一段视频裁成1秒',('v3',0))
    add('第二段视频保留最后1秒',('v1',1000))
    add('把第1条字幕删除',None)
    add('在第1秒分割选中的视频','v0')
    add('把被选中的视频静音','v0')
    add('把该素材静音','v1',targetSourceAssetId='A')
    add('把该素材静音',None,targetSourceAssetId='B')
    add('把该素材静音',None,targetSourceAssetId='gone')
    add('选区内的视频静音','v2',targetMarkRange={'startMs':4000,'endMs':6000})
    add('选区内的视频静音',None,targetMarkRange={'startMs':4100,'endMs':5900})
    add('把选中的视频静音',None,selectedClipIds=['v0','v1'])
    add('第2个视频静音',None,disabled='v1')
    add('把下一个视频静音',None,selection='v3')
    add('倒数第3个视频静音','v1',selection='')
    add('把第3个视频原声静音','v2')
    add('删除名为森林的镜头',None)
    add('「删除第2个视频」是什么意思？',None)
    add('怎么删除第三个视频',None)
    add('不要静音，删除第一段',None)
    add('删除第一段然后删除第三段',None)
    add('把第1000000000000000000000000个视频静音',None)
    add('把“第一个”视频删除',None)
    add('把第一段和第三段静音',None)
    add('把账号取消然后删除第三段',None)
    add('把选定的第二段静音',None,selectedClipIds=['v0','v2'])
    add('把末尾视频静音','v3')
    add('把那一个静音',None,selection='')
    add('把字幕内容写为：删除第2个视频',None)
    results=[]
    for q,want,selection,kw in cases:
        kw=dict(kw); disabled=kw.pop('disabled',None)
        clips=[dict(c,disabled=c['id']==disabled) for c in seed]
        r=dict(op='plan',prompt=q,connection={'kind':'local'},selectedClipId=selection,playheadMs=1500,project=dict(clips=clips,assets=[dict(id='A',kind='video',hasAudio=True),dict(id='B',kind='video',hasAudio=True)]),**kw)
        o=json.loads(subprocess.check_output([exe],input=json.dumps(r).encode(),timeout=8));cmds=o.get('commands',[])
        extracted=[c for c in cmds if 'clipId' in c]; target=extracted[0]['clipId'] if len(extracted)==1 else None
        expected=want[0] if isinstance(want,tuple) else want
        ok=target==expected and len(extracted)<=1 and (not isinstance(want,tuple) or extracted[0].get('inMs')==want[1])
        results.append(dict(prompt=q,expected=want,actual=cmds,passed=ok))
    print(json.dumps(results,ensure_ascii=False,indent=2));print(sum(x['passed'] for x in results),'/',len(results),file=sys.stderr);return all(x['passed']for x in results)
if __name__=='__main__':sys.exit(0 if run(sys.argv[1])else 1)
