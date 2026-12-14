import {spawnSync} from 'node:child_process';
import {mkdir,readFile,readdir,writeFile} from 'node:fs/promises';
import {dirname,join,resolve} from 'node:path';
import {composition} from './composition.mjs';

const [request,destination] = process.argv.slice(2).map(path=>resolve(path));
try {
  const input=JSON.parse(await readFile(request,'utf8'));
  const dir=join(dirname(request),'composition'), output=join(dir,'frames');
  await mkdir(dir,{recursive:true});
  await writeFile(join(dir,'index.html'),composition(input));
  process.env.PRODUCER_RESTRICT_PAGE_NETWORK='1';
  process.env.PRODUCER_DISABLE_HEALTH_WORKER='1';
  process.env.HYPERFRAMES_FFMPEG_PATH=input.ffmpeg;
  process.env.PRODUCER_HEADLESS_SHELL_PATH=input.chrome;
  const {createRenderJob,executeRenderJob}=await import('@hyperframes/producer');
  const job=createRenderJob({fps:input.fps,quality:'draft',format:'png-sequence',workers:1,useGpu:false,
    maxRenderMs:110000,hdrMode:'force-sdr'});
  const abort=new AbortController();
  const deadline=setTimeout(()=>abort.abort(),115000);
  const stop=()=>abort.abort();
  process.on('SIGTERM',stop);
  process.on('SIGINT',stop);
  try {
    await executeRenderJob(job,dir,output,undefined,abort.signal);
  } finally {
    clearTimeout(deadline);
    process.off('SIGTERM',stop);
    process.off('SIGINT',stop);
  }
  const frames=(await readdir(output)).filter(name=>/^frame_\d{6}\.png$/.test(name));
  if (frames.length!==input.frames) throw new Error('帧数不符 · '+frames.length+'/'+input.frames);
  const overlay=input.spec.mode==='overlay';
  const h264=process.platform==='darwin'?'h264_videotoolbox':process.platform==='win32'?'libopenh264':'libx264';
  const codec=overlay?['-c:v','prores_ks','-profile:v','4','-pix_fmt','yuva444p10le','-threads','2']
    :['-c:v',h264,'-b:v','5M','-pix_fmt','yuv420p','-movflags','+faststart'];
  const result=spawnSync(input.ffmpeg,['-nostdin','-v','error','-y','-framerate',String(input.fps),'-start_number','1','-i',
    join(output,'frame_%06d.png'),'-an',...codec,destination],{encoding:'utf8',timeout:60000,windowsHide:true});
  if (result.error || result.status!==0) throw new Error(result.stderr || result.error?.message || '编码失败');
} catch(error) {
  console.error('ANTCUT_MOTION_ERROR '+error.message);
  process.exitCode=1;
}
