"""Independent decoded synthetic output check; never reads project or planner data."""
from array import array
import json, math, pathlib, subprocess, sys
root=pathlib.Path(sys.argv[1])
def run(*cmd): return subprocess.check_output(list(map(str,cmd)))
def pcm(path):
    a=array('h');a.frombytes(run('ffmpeg','-nostdin','-v','error','-i',path,'-map','0:a:0','-ar','16000','-ac','1','-f','s16le','pipe:1'))
    if sys.byteorder!='little':a.byteswap()
    return a
def rgb(path,at):
    return list(run('ffmpeg','-nostdin','-v','error','-ss',at,'-i',path,'-an','-frames:v','1','-vf','scale=1:1','-pix_fmt','rgb24','-f','rawvideo','pipe:1'))
out=root/'actual-native.mp4'
info=json.loads(run('ffprobe','-v','error','-show_entries','stream=codec_type,duration','-of','json',out))
duration={v['codec_type']:float(v['duration']) for v in info['streams']}
assert set(duration)=={'audio','video'} and max(abs(v-8.) for v in duration.values())<.05,duration
a=pcm(out)
metrics=[]
for k in range(2):
    src=root/f'take-{k}.mov';b=pcm(src);offset=64000*k
    blocks=[j for j in range(0,64000-1600,1600) if sum(x*x for x in b[j:j+1600])/1600>80**2]
    assert len(blocks)>=6 and blocks[-1]<62400,(k,blocks)
    # Find codec/priming skew on non-silent samples only, not on long zero tails.
    index=[j+i for j in blocks for i in range(0,1600,8)]
    def val(shift):
        ref=[b[i] for i in index];got=[a[i+offset+shift] for i in index]
        xx=sum(x*x for x in ref);yy=sum(y*y for y in got);xy=sum(x*y for x,y in zip(ref,got))
        return xy/math.sqrt(max(1,xx*yy))
    coarse=max(range(-160,161,4),key=val);lag=max(range(coarse-4,coarse+5),key=val)
    local=[]
    for j in blocks:
        x=b[j:j+1600];y=a[offset+j+lag:offset+j+lag+1600]
        xx=sum(t*t for t in x);yy=sum(t*t for t in y);xy=sum(t*u for t,u in zip(x,y))
        local.append([xy/math.sqrt(max(1,xx*yy)),10*math.log10(max(1,yy)/max(1,xx))])
    r=val(lag);gain=max(abs(g) for _,g in local);worst=min(rho for rho,_ in local)
    # A clipped or duplicated syllable changes local gain/correlation even if
    # the remaining artistically plausible clip has the correct length.
    assert abs(lag)<=80 and r>.94 and worst>.86 and gain<2.0,(k,lag,r,worst,gain)
    original=rgb(src,1);render=rgb(out,k*4+1);assert sum(abs(u-v) for u,v in zip(original,render))<24,(original,render)
    metrics.append(dict(take=k,lag_samples=lag,overall_correlation=r,min_voiced_block_correlation=worst,worst_gain_delta_db=gain,voiced_blocks=len(blocks),voiced_measurements=[dict(source_ms=j*1000//16000,output_ms=4000*k+j*1000//16000,correlation=row[0],gain_delta_db=row[1]) for j,row in zip(blocks,local)],source_rgb=original,output_rgb=render))
print(json.dumps(dict(duration=duration,measures=metrics),indent=2))
