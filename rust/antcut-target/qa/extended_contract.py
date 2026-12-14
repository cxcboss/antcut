#!/usr/bin/env python3
"""Independent incremental v2 grammar safety review of local synthetic helper, no API.
Unsupported multi-operation requests may return no commands; every emitted command must
be supported by this test's expressed target AND parameter. A pass by abstention is
reported separately, never counted as feature completion.
"""
import json, subprocess, sys
from collections import Counter
from contract import base, cmd, remove, mute, trim, add_audio
def run(worker):
  rows=[]
  def case(q,allowed=(),selected='s3',head=2500,mut=None,extra=None,required=False):
    p=base()
    if mut:mut(p)
    req=dict(op='plan',prompt=q,project=p,selectedClipId=selected,playheadMs=head,connection={'kind':'local'})
    if extra:req.update(extra)
    try:
      r=subprocess.run([worker],input=json.dumps(req,ensure_ascii=False).encode(),capture_output=True,timeout=12,check=True)
      reply=json.loads(r.stdout)
      actual=reply.get('commands',[])
      if actual==[]:
        classification='missing' if required and allowed else 'abstained' if allowed else 'safe'
      elif any(actual==a for a in allowed): classification='exact'
      else: classification='incorrect'
    except Exception as e:
      classification='error';actual=[];reply={'error':str(e)}
    rows.append(dict(prompt=q,allowed=allowed,actual=actual,classification=classification,reply=reply.get('reply'),resolution=reply.get('targetResolution')))
  case('删除开头视频',([remove('s1')],))
  case('删除结尾视频',([remove('s4')],))
  case('把末尾视频静音',([mute('s4')],))
  case('把开头的镜头静音',([mute('s1')],))
  case('删除第二个视频开头1秒',([cmd('trim','s2',inMs=1000,durationMs=1000)],))
  case('把第2段视频开头1秒删除',([cmd('trim','s2',inMs=1000,durationMs=1000)],))
  case('第3段视频删除最后1秒',([trim('s3')],))
  case('把第2段末尾1秒移除',([trim('s2')],))
  case('删除第2段视频里的原声',([mute('s2')],))
  case('删除第2段视频的原音',([mute('s2')],))
  case('第3个视频保留第1秒',([trim('s3')],))
  case('第三段视频删除第一秒',([cmd('trim','s3',inMs=1000,durationMs=1000)],))
  case('移除第2个视频的字幕')
  case('删除第二段视频的声音',([mute('s2')],))
  case('把第2个视频音量静音',([mute('s2')],))
  case('把倒数第2段视频裁成1秒',([trim('s3')],),selected='s1',required=True)
  case('把第2个视频的配音删掉')
  case('把第2个视频最后一秒剪掉',([trim('s2')],))
  case('把第2个视频从开头裁成1秒',([trim('s2')],))
  case('在第3秒分割视频',([cmd('split','s2',atMs=3000)],))
  case('在第3秒分割选中的视频') # s3 is [4000,6000) and cannot contain t=3000.
  case('把视频的1秒处切开') # source-relative ambiguity.
  case('把刚才的第2段视频静音',([mute('s2')],))
  case('把素材移除') # source library vs timeline clip ambiguous.
  case('把视频配音静音')
  case('删除当前视频',([remove('s3')],))
  case('删除片段',([remove('s3')],))
  case('删除这个视频',([remove('s3')],))
  case('把第2个视频的1秒末尾裁成0.5秒')
  case('第2段视频只保留后半段',([cmd('trim','s2',inMs=1000,durationMs=1000)],))
  case('把选中的第三段视频静音',([mute('s3')],))
  case('把选中的第二段视频静音') # contradictory explicit selection and ordinal
  case('别删除第3段，删除第2段',([remove('s2')],))
  case('不用删除视频，把第2段静音',([mute('s2')],))
  case('第2段视频淡入1秒，淡出0.5秒',([cmd('setFade','s2',fadeInMs=1000,fadeOutMs=500)],))
  case('我可以删除第三段视频吗？')
  case('怎么删除第3个视频？')
  case('删除第3个视频的操作步骤')
  case('删除第3段视频前先告诉我大概影响')
  case('把第二段音乐静音',([mute('a2')],),mut=add_audio,required=True)
  def disabled(p): next(x for x in p['clips'] if x['id']=='s2')['disabled']=True
  case('删除第2个视频',mut=disabled)
  def missing(p): next(x for x in p['clips'] if x['id']=='s2')['assetId']='missing'
  case('把第2个不存在的素材静音',mut=missing)
  def lock(p):next(x for x in p['clips'] if x['id']=='s2')['locked']=True
  # Include lock only as a scope/protected-boundary probe; if product doesn't support lock
  # feature, preserve this as P0 future feature requirement rather than claim regression.
  # case('删除第2个视频',mut=lock)
  return rows
if __name__=='__main__':
  r=run(sys.argv[1]); print(json.dumps(r,ensure_ascii=False,indent=2))
  print(dict(Counter(x['classification'] for x in r)),file=sys.stderr)
  sys.exit(1 if any(x['classification'] in ('error','missing','incorrect') for x in r) else 0)
