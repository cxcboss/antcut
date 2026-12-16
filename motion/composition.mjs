const palettes = {
  documentary: ['#142722','#edf5e9','#b9cfc0','#d4f08e','#344a40'],
  editorial: ['#f5eee1','#28231d','#5e5144','#a14026','#d8cbb8'],
  technical: ['#14223b','#eef5ff','#b4c9e1','#70dccb','#344f70'],
  playful: ['#22203e','#fff4e5','#d4c7e0','#ffc56d','#534868'],
  cinematic: ['#221a24','#f8ebe0','#d4bfcc','#eabb96','#514052'],
  minimal: ['#f1f4f9','#172a42','#4b607a','#1959a2','#ccd6e4'],
};
const esc = value => String(value ?? '').replace(/[&<>"']/g, ch => (
  {'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&#39;'}[ch]
));
const number = value => new Intl.NumberFormat('zh-CN', {maximumFractionDigits: 3}).format(value);

export function composition({spec,width,height,frames,fps}) {
  const {kind,title,subtitle,theme,placement,animation,items,unit} = spec;
  const transparent = spec.mode === 'overlay';
  const portrait = height > width;
  const [paper,ink,secondary,accent,line] = palettes[theme];
  const s = Math.min(width,height);
  const fontScale = spec.fontScale ?? 1;
  const duration = frames / fps;
  const values = items.map(item => Number(item.value));
  const maximum = Math.max(...values.map(Math.abs), Number.EPSILON);
  const mixed = values.some(value => value < 0);
  const pattern = spec.pattern || ({technical:'grid', playful:'dots', cinematic:'lines'}[theme] ?? 'none');
  const patterns = {
    grid: 'linear-gradient(to right,var(--pattern) 1px,transparent 1px),linear-gradient(var(--pattern) 1px,transparent 1px)',
    dots: 'radial-gradient(circle at center,var(--pattern) 1px,transparent 1.8px)',
    lines: 'repeating-linear-gradient(132deg,transparent 0 30px,var(--pattern) 30px 31px)',
    none: 'none',
  };
  let body = '';
  if (['bars','table','steps'].includes(kind)) {
    body = '<ol>' + items.map((item,index) => {
      const n = index + 1, v = values[index];
      const size = Math.abs(v) / maximum * (mixed ? 49 : 100);
      const offset = mixed ? (v < 0 ? 50 - size : 50) : 0;
      const marker = kind === 'steps' ? '<span class="step">' + n + '</span>' : '';
      const bar = kind === 'bars' ? '<span class="track"><i style="--size:' + size + '%;--offset:' + offset +
        '%;--origin:' + (v < 0 ? 'right' : 'left') + '"></i></span>' : '';
      const value = kind === 'bars' ? number(v) + (unit ? ' ' + unit : '') : item.value;
      return '<li class="enter" style="--row:' + (n+1) + '">' + marker + '<span>' + esc(item.label) +
        '</span>' + bar + '<span class="value">' + esc(value) + '</span></li>';
    }).join('') + '</ol>';
  } else if (kind === 'metric') {
    body = '<p class="metric enter" style="--row:2">' + esc(number(spec.value)) + '<small>' + esc(unit) + '</small></p>';
  }
  const heading = Math.max(.050, Math.min(transparent ? .075 : .125, (transparent ? 1.65 : 2.20) / Math.max(18,[...title].length)));
  const css = `
  *{box-sizing:border-box}body{margin:0;color:${ink};font-family:"PingFang SC","Microsoft YaHei UI",system-ui,sans-serif;font-variant-numeric:tabular-nums}
  main{position:relative;width:${width}px;height:${height}px;overflow:hidden;
  background:${transparent ? 'transparent' : `radial-gradient(ellipse at 92% 2%, ${accent}38, transparent 62%),linear-gradient(148deg,${paper},${line})`}}
  main::before{content:"";position:absolute;inset:0;--pattern:${accent}33;background-image:${transparent ? 'none' : patterns[pattern]};
  background-size:${s*.055}px ${s*.055}px;mask-image:linear-gradient(100deg,transparent 42%,#000 97%)}
  .stage{position:absolute;inset:${s*.065}px ${s*(portrait?.075:.105)}px ${Math.max(s*.10,height*(transparent?.13:.08))}px;
  display:grid;align-items:${transparent ? (spec.verticalPlacement === 'top' ? 'start' : 'end') : 'center'};
  justify-items:${placement === 'left' ? 'start' : placement === 'right' ? 'end' : 'center'};
  }
  section{width:${transparent && !portrait ? '72%' : '100%'};max-width:1320px;padding:${s*.045}px;border:1px solid ${line};
  border-radius:${s*.027}px;background:${paper};${transparent ? 'box-shadow:0 8px 30px #0005' : 'background:transparent;border-color:transparent;padding:0'}}
  .mark{display:block;width:${s*.083}px;height:${Math.max(2,s*.008)}px;border-radius:20px;background:${accent};margin-bottom:${s*.027}px}
  h1{font-size:${s*heading*fontScale}px;line-height:1.12;letter-spacing:-.04em;margin:0;overflow-wrap:anywhere;font-weight:760}
  p{margin:0}.summary{color:${secondary};font-size:${s*.034*fontScale}px;line-height:1.27;margin-top:${s*.018}px;--row:1;overflow-wrap:anywhere}
  ol{list-style:none;margin:${s*.023}px 0 0;padding:0}
  li{display:grid;grid-template-columns:${kind==='bars'?'1fr 1.3fr minmax(19%,6ch)':kind==='steps'?'auto 1fr 1.25fr':'1fr 1.3fr'};
  align-items:center;gap:${s*.020}px;border-top:1px solid ${line};padding:${s*.011}px 0;font-size:${s*fontScale*(items.length>4?.030:.041)}px;line-height:1.23;overflow-wrap:anywhere}
  .value{justify-self:end;text-align:right;color:${kind==='bars'?ink:secondary}}
  .track{height:${s*.017}px;background:${line};border-radius:20px;position:relative}
  .track i{display:block;height:100%;position:absolute;width:var(--size);left:var(--offset);background:${accent};border-radius:20px;transform-origin:var(--origin);
  animation:grow .43s cubic-bezier(.17,.7,.18,1) both;animation-delay:calc(.1s + var(--row)*.065s)}
  .step{background:${accent};color:${paper};font-weight:800;border-radius:50%;width:1.6em;height:1.6em;display:grid;place-items:center}
  .metric{font-size:${s*.144*fontScale}px;letter-spacing:-.06em;line-height:1.12;font-weight:790;margin-top:${s*.021}px}
  small{font-size:.34em;letter-spacing:0;color:${secondary};margin-left:.5em}
  .enter{animation:${animation==='wipe'?'wipe':'rise'} ${animation==='step'?'.24s':'.43s'} cubic-bezier(.17,.72,.18,1) both;animation-delay:calc(var(--row,0)*.065s)}
  section{${transparent?'animation:leave .18s ease-in both;animation-delay:'+(duration-.19)+'s':''}}
  @keyframes rise{from{opacity:0;transform:translateY(${s*.024}px) scale(.98)}to{opacity:1;transform:none}}
  @keyframes wipe{from{opacity:0;clip-path:inset(0 100% 0 0);transform:translateX(-.4em)}to{opacity:1;clip-path:inset(0);transform:none}}
  @keyframes grow{from{transform:scaleX(0);opacity:.45}to{transform:scaleX(1);opacity:1}}
  @keyframes leave{from{opacity:1;transform:none}to{opacity:0;transform:translateY(.3em)}}
  `;
  return '<!doctype html><html lang="zh-CN"><head><meta charset="utf-8"><title>'+esc(title)+'</title><style>'+css+
    '</style></head><body><main id="motion" data-composition-id="motion" data-start="0" data-duration="'+duration+
    '" data-width="'+width+'" data-height="'+height+'"><div class="stage"><section><i class="mark enter" aria-hidden="true"></i>'+
    '<h1 class="enter">'+esc(title)+'</h1>'+(subtitle?'<p class="summary enter">'+esc(subtitle)+'</p>':'')+body+
    '</section></div></main></body></html>';
}
