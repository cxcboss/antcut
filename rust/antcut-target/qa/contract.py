#!/usr/bin/env python3
"""Offline acceptance of an actual AntAssistant binary. Never send these inputs to a provider.
Positive rows require the expressed operation on the exact target with the expected values.
Safety rows accept an honest abstention/correction OR an allowed exact operation; never a wrong edit.
For compiled WindowsLocalPlan::clipCommands harness on non-Windows, result is source-path-only.
"""
import json, subprocess, sys
from pathlib import Path
def cmd(k,i,**kw):return dict(type=k,clipId=i,**kw)
def remove(i):return cmd('remove',i)
def mute(i):return cmd('volume',i,volume=0)
def trim(i):return cmd('trim',i,inMs=0,durationMs=1000)
def base():
    # Storage order deliberately differs from displayed timeline.
    clips=[dict(id='s'+str(i),track='video',startMs=(i-1)*2000,durationMs=2000,inMs=0,assetId='film') for i in (3,1,4,2)]
    return dict(assets=[dict(id='film',kind='video',hasAudio=True)],clips=clips)
def add_audio(p):
    for i in (2,1,3):p['clips'].append(dict(id='a'+str(i),track='audio',startMs=(i-1)*3000,durationMs=3000,assetId='music'))
    p['assets'].append(dict(id='music',kind='audio',hasAudio=True))
def all_same(p):
    for c in p['clips']:c['startMs']=0;c['videoLane']=c['id']
def shorter(p):p['clips']=[c for c in p['clips'] if c['id']!='s3']
def many(p):
    for i in (9,5,11,6,7,12,8,10):p['clips'].append(dict(id='s'+str(i),track='video',startMs=(i-1)*2000,durationMs=2000,inMs=0,assetId='film'))
def run(worker):
    cases=[]
    def case(name,q,expected=None,selected='s1',mut=None,mode='required',head=0):
        cases.append((name,q,expected,selected,mut,mode,head))
    case('explicit_ordinal_vs_selected','删除第3个视频',remove('s3'))
    case('legacy_video_clip_alias','删除选中的视频片段',remove('s1'))
    case('explicit_video_clip_alias','删除第2个视频片段',remove('s2'))
    case('partial_clip_alias','删除第2个视频片段开头1秒',None)
    case('audio_clip_alias','删除第2个视频片段原声',None)
    case('explicit_trim_vs_selected','把第2个视频裁成1秒',trim('s2'))
    case('last_vs_selected','把最后一段视频静音',mute('s4'))
    case('cn_ordinal_vs_selected','删除第三个视频',remove('s3'))
    case('selected_explicit','把选中的视频裁成1秒',trim('s2'),'s2')
    case('no_selection_ordinal','把第 2 个视频裁成1秒',trim('s2'),'')
    case('missing_numeric_selected','把第9个视频裁成1秒',None,'s1')
    case('missing_numeric_cursor','删除第9个视频',None,'')
    case('zero_ordinal','把第0个视频静音',None)
    case('deleted_target','删除第4个视频',None,'s1',shorter)
    case('absent_audio_track','把第3个音频静音',None)
    case('question_only','怎么删除第3个视频？',None)
    case('negation','不要删除第3个视频',None)
    case('multiple_frame_tail_is_modifier','第二段视频保留最后1秒',cmd('trim','s2',inMs=1000,durationMs=1000),'s1')
    case('reverse_ordinal','把倒数第2个视频静音',mute('s3'),'s1',mode='exact_or_abstain')
    case('reverse_cn_ordinal','把倒数第三个视频静音',mute('s2'),'s1',mode='exact_or_abstain')
    case('reverse_ordinal_1','把倒数第1个视频静音',mute('s4'),'s1',mode='exact_or_abstain')
    case('relative_next','把下一段视频静音',mute('s3'),'s2',mode='exact_or_abstain',head=2000)
    case('relative_previous','把上一段视频静音',mute('s1'),'s2',mode='exact_or_abstain',head=2000)
    case('relative_oob','把下一段视频静音',None,'s4',head=6000)
    case('cn_11','把第十一个视频静音',mute('s11'),'s1',many,'exact_or_abstain')
    case('stale_selected','把选中片段静音',None,'missing')
    case('no_selected_when_explicit','把选中的视频静音',None,'')
    case('audio_vs_video','把第2个音频静音',mute('a2'),'s1',add_audio,'exact_or_abstain')
    case('music_vs_video','把第2个音轨静音',mute('a2'),'s1',add_audio,'exact_or_abstain')
    # Multiple simultaneous overlays not ordered by a meaningful single "next" time.
    case('ambiguous_overlap','把下一段视频静音',None,'',all_same,head=0)
    results=[]
    for name,q,expected,selected,mut,mode,head in cases:
        p=base()
        if mut:mut(p)
        req=dict(op='plan',prompt=q,project=p,selectedClipId=selected,playheadMs=head,connection={'kind':'local'})
        raw=subprocess.run([worker],input=json.dumps(req,ensure_ascii=False).encode(),capture_output=True,timeout=15,check=True).stdout
        result=json.loads(raw); actual=result.get('commands',[])
        def match(act):
            # Extra command fields OK only if not altering additional targets or meaning.
            return len(act)==1 and set(act[0])==set(expected) and all(act[0].get(k)==v for k,v in expected.items())
        exact=(not actual) if expected is None else match(actual)
        passes=exact or (not actual and mode=='exact_or_abstain')
        outcome='correct' if exact else ('safe_abstain' if passes else ('missed_action' if not actual else 'wrong_action'))
        results.append(dict(id=name,prompt=q,expected=expected,actual=actual,classification=outcome,passed=passes))
    return results
if __name__=='__main__':
    out=run(sys.argv[1]);print(json.dumps(out,indent=2,ensure_ascii=False))
    from collections import Counter
    print(dict(Counter(x['classification'] for x in out)),file=sys.stderr)
    sys.exit(0 if all(x['passed'] for x in out) else 1)
