// The packaged worker only reads local files. One OCR/model session serves the entire frame batch.
const fs = require('node:fs');
const path = require('node:path');
const crypto = require('node:crypto');
const jpeg = require('jpeg-js');
const {createWorker, PSM} = require('tesseract.js');
const ort = require('onnxruntime-web/wasm');

async function classifier() {
    ort.env.wasm.numThreads = 1;
    const labels = fs.readFileSync(path.join(__dirname, 'imagenet_classes.txt'), 'utf8').trim().split(/\r?\n/);
    const session = await ort.InferenceSession.create(fs.readFileSync(path.join(__dirname, 'squeezenet.onnx')), {
        executionProviders: ['wasm']
    });
    return async image => {
        const side = 224, plane = side * side;
        const tensor = new Float32Array(3 * plane);
        const means = [0.485, 0.456, 0.406], std = [0.229, 0.224, 0.225];
        const crop = Math.min(image.width, image.height);
        for (let y = 0; y < side; ++y) {
            const sy = Math.floor((image.height - crop) / 2 + (y + .5) * crop / side);
            for (let x = 0; x < side; ++x) {
                const sx = Math.floor((image.width - crop) / 2 + (x + .5) * crop / side);
                const pixel = (sy * image.width + sx) * 4;
                for (let c = 0; c < 3; ++c)
                    tensor[c * plane + y * side + x] = (image.data[pixel + c] / 255 - means[c]) / std[c];
            }
        }
        const result = await session.run({[session.inputNames[0]]: new ort.Tensor('float32', tensor, [1, 3, side, side])});
        const values = result[session.outputNames[0]].data;
        const max = Math.max(...values);
        const sum = values.reduce((s, v) => s + Math.exp(v - max), 0);
        return 1 / sum >= .3 ? labels[values.indexOf(max)] : '';
    };
}

function captionInk(image, box) {
    // Compare the pixels in the line with a collar around it to exclude background colors.
    const {x0, y0, x1, y1} = box;
    const margin = Math.max(4, Math.round((y1 - y0) * .25));
    const left = Math.max(0, x0 - margin), right = Math.min(image.width, x1 + margin);
    const top = Math.max(0, y0 - margin), bottom = Math.min(image.height, y1 + margin);
    const buckets = new Map();
    const keys = new Uint16Array((right - left) * (bottom - top));
    let inner = 0, outer = 0;
    for (let y = top; y < bottom; ++y) for (let x = left; x < right; ++x) {
        const i = (y * image.width + x) * 4;
        const r = image.data[i], g = image.data[i + 1], b = image.data[i + 2];
        const key = ((r >> 5) << 6) + ((g >> 5) << 3) + (b >> 5);
        keys[(y - top) * (right - left) + x - left] = key;
        const bucket = buckets.get(key) || {key, inside: 0, outside: 0, r: 0, g: 0, b: 0};
        if (x >= x0 && x < x1 && y >= y0 && y < y1) {
            ++inner; ++bucket.inside;
            bucket.r += r; bucket.g += g; bucket.b += b;
        } else { ++outer; ++bucket.outside; }
        buckets.set(key, bucket);
    }
    const support = c => c.inside - 1.6 * c.outside * inner / Math.max(outer, 1);
    const candidates = [...buckets.values()].filter(b => support(b) >= Math.max(6, inner * .002))
        .sort((a, b) => support(b) - support(a));
    const color = c => [c.r, c.g, c.b].map(v => Math.round(v / c.inside));
    const difference = (a, b) => Math.max(...a.map((v, i) => Math.abs(v - b[i])));
    const clusters = [], keysToCluster = new Map();
    for (const c of candidates) {
        const rgb = color(c);
        let group = clusters.find(g => difference(g.seed, rgb) <= 55);
        if (!group) {
            if (clusters.length >= 10) continue;
            group = {key: clusters.length, seed: rgb, inside: 0, r: 0, g: 0, b: 0};
            clusters.push(group);
        }
        keysToCluster.set(c.key, group.key);
        for (const field of ['inside', 'r', 'g', 'b']) group[field] += c[field];
    }
    if (!clusters.length) return {};
    for (let i = 0; i < keys.length; ++i) keys[i] = keysToCluster.get(keys[i]) ?? 65535;
    clusters.sort((a, b) => b.inside - a.inside);
    const hex = c => '#' + color(c).map(x => x.toString(16).padStart(2, '0')).join('');
    const [first] = clusters;
    // Thin rays distinguish the fill enclosed by an outline from the outer stroke against the background.
    const width = right - left, height = bottom - top, limit = Math.min(8, Math.max(3, Math.round((y1 - y0) * .15)));
    function contact(from, to) {
        let borders = 0, hits = 0;
        const widths = [];
        for (let y = 1; y < height - 1; ++y) for (let x = 1; x < width - 1; ++x) {
            if (keys[y * width + x] !== from.key) continue;
            for (const [dx, dy] of [[1, 0], [-1, 0], [0, 1], [0, -1]]) {
                if (keys[(y + dy) * width + x + dx] === from.key) continue;
                ++borders;
                let thickness = 0;
                for (let j = 1; j <= limit; ++j) {
                    const nx = x + dx * j, ny = y + dy * j;
                    if (nx < 0 || ny < 0 || nx >= width || ny >= height) break;
                    const key = keys[ny * width + nx];
                    if (key === to.key) ++thickness;
                    else if (key === from.key || thickness) break;
                }
                if (thickness) { ++hits; widths.push(thickness); }
            }
        }
        widths.sort((a, b) => a - b);
        return {ratio: hits / Math.max(borders, 1), thickness: widths[Math.floor(widths.length / 2)]};
    }
    let best;
    for (const other of clusters.slice(1, 5)) {
        // Compression and antialiasing can create several near-identical shades along the same letter.
        const contrast = difference(color(first), color(other));
        if (contrast < 85) continue;
        const a = contact(first, other), b = contact(other, first);
        if (Math.max(a.ratio, b.ratio) < .46 || Math.abs(a.ratio - b.ratio) < .12) continue;
        const [fill, stroke, metric] = a.ratio > b.ratio ? [first, other, a] : [other, first, b];
        const score = Math.abs(a.ratio - b.ratio) * contrast * Math.sqrt(other.inside);
        if (!best || best.score < score) best = {fill, stroke, metric, score};
    }
    if (!best) return {color: hex(first)};
    return {color: hex(best.fill), outlineEnabled: true, outlineColor: hex(best.stroke),
            outlineWidthRatio: best.metric.thickness / Math.min(image.width, image.height)};
}

function rawLines(data) {
    return (data.blocks || []).flatMap(b => b.paragraphs.flatMap(p => p.lines)).filter(l => l.text.trim());
}
function recognizedLines(data) {
    return rawLines(data).filter(l => l.confidence >= 50);
}
// Real decoded pixels, plus a coarse grid to collapse visually held frames.
function textFrameIdentities(image) {
    const {width:w,height:h,data}=image;
    const exact=crypto.createHash('sha256').update(String(w)+'x'+String(h)+'|').update(Buffer.from(data)).digest('hex');
    const coarse=[];
    for(let y=0;y<8;++y)for(let x=0;x<8;++x){
        const left=Math.floor(x*w/8),right=Math.min(w,Math.max(left+1,Math.floor((x+1)*w/8)));
        const top=Math.floor(y*h/8),bottom=Math.min(h,Math.max(top+1,Math.floor((y+1)*h/8)));
        const sums=[0,0,0];let count=0;
        for(let row=top;row<bottom;++row)for(let col=left;col<right;++col){
            const p=(row*w+col)*4;++count;
            for(let c=0;c<3;++c)sums[c]+=data[p+c];
        }
        if(!count)return {};
        for(let c=0;c<3;++c)coarse.push(Math.floor(sums[c]/count)>>5);
    }
    return {observedFrameSha256:exact,observedFrameCoarseSha256:crypto.createHash('sha256').update(Buffer.from(coarse)).digest('hex')};
}

// Text outlines can merge with their colored fill in the full-frame OCR pass. Find rows
// with repeated horizontal edges, then isolate the lighter or darker glyph ink on white.
async function readMissedLines(ocr, image, known) {
    const {width, height} = image;
    const gray = new Uint8Array(width * height);
    const rows = [];
    for (let y = 0; y < height; ++y) {
        let edges = 0, first = width, last = 0;
        for (let x = 0; x < width; ++x) {
            const i = y * width + x, p = i * 4;
            gray[i] = (image.data[p] * .299 + image.data[p + 1] * .587 + image.data[p + 2] * .114);
            if (x > 1 && Math.abs(gray[i] - gray[i - 2]) > 55) {
                ++edges; first = Math.min(first, x - 2); last = x;
            }
        }
        if (edges >= Math.max(8, width * .015) && last - first >= width * .06)
            rows.push({y, first, last});
    }
    const bands = [];
    for (const row of rows) {
        const last = bands[bands.length - 1];
        if (!last || row.y > last.bottom + 2) {
            bands.push({left: row.first, right: row.last, top: row.y, bottom: row.y});
        } else {
            last.left = Math.min(last.left, row.first); last.right = Math.max(last.right, row.last);
            last.bottom = row.y;
        }
    }
    let attempts = 0;
    for (const band of bands) {
        const w = band.right - band.left + 1, h = band.bottom - band.top + 1;
        if (h < 6 || h > height * .15 || w < 2.2 * h) continue;
        if (known.some(line => {
            const b = line.bbox;
            return Math.abs((b.y0 + b.y1) / 2 - (band.top + band.bottom) / 2) < h / 2 &&
                Math.min(b.x1, band.right) - Math.max(b.x0, band.left) > w * .7;
        })) continue;
        if (++attempts > 4) break;
        const histogram = new Uint32Array(256);
        for (let y = band.top; y <= band.bottom; ++y)
            for (let x = band.left; x <= band.right; ++x) ++histogram[gray[y * width + x]];
        let total = 0;
        for (let v = 0; v < 256; ++v) total += histogram[v] * v;
        let best = 0, threshold = 0, count = 0, sum = 0;
        for (let v = 0; v < 255; ++v) {
            count += histogram[v]; sum += histogram[v] * v;
            if (count === 0 || count === w * h) continue;
            const variance = (total * count - sum * w * h) ** 2 / (count * (w * h - count));
            if (variance > best) { best = variance; threshold = v; }
        }
        const dark = histogram.slice(0, threshold + 1).reduce((a, b) => a + b, 0);
        const inkIsDark = dark < w * h / 2;
        const scale = Math.min(3, Math.max(1, Math.ceil(42 / h))), pad = 12;
        const outWidth = w * scale + 2 * pad, outHeight = h * scale + 2 * pad;
        const input = Buffer.alloc(outWidth * outHeight * 4, 255);
        for (let y = 0; y < h * scale; ++y) for (let x = 0; x < w * scale; ++x) {
            const v = gray[(band.top + Math.floor(y / scale)) * width + band.left + Math.floor(x / scale)];
            if ((v <= threshold) === inkIsDark) {
                const i = ((y + pad) * outWidth + x + pad) * 4;
                input[i] = input[i + 1] = input[i + 2] = 0;
            }
        }
        await ocr.setParameters({tessedit_pageseg_mode: PSM.SINGLE_LINE});
        const bytes = jpeg.encode({data: input, width: outWidth, height: outHeight}, 95).data;
        const {data} = await ocr.recognize(bytes, {}, {blocks: true});
        for (const line of recognizedLines(data)) {
            const b = line.bbox;
            const X = v => Math.max(0, Math.min(width, band.left + (v - pad) / scale));
            const Y = v => Math.max(0, Math.min(height, band.top + (v - pad) / scale));
            const bbox = {x0: Math.floor(X(b.x0)), x1: Math.ceil(X(b.x1)),
                          y0: Math.floor(Y(b.y0)), y1: Math.ceil(Y(b.y1))};
            if (line.text.trim().length > 1) known.push({...line, bbox});
        }
    }
}

async function main() {
    const request = JSON.parse(fs.readFileSync(0, 'utf8'));
    const captionsOnly = request.op === 'captions';
    const candidateOnly = request.op === 'ocrCandidates';
    const includeLow = request.visualTextStudy === true && !captionsOnly;
    const classify = captionsOnly || candidateOnly ? null : await classifier();
    const ocr = await createWorker(['chi_sim', 'eng'], 1, {langPath: __dirname, gzip: false, cacheMethod: 'none'});
    try {
        const segments = [], captions = [];
        for (const encoded of request.images) {
            const bytes = Buffer.from(encoded, 'base64');
            const image = jpeg.decode(bytes, {useTArray: true});
            await ocr.setParameters({tessedit_pageseg_mode: PSM.SPARSE_TEXT});
            const {data} = await ocr.recognize(bytes, {}, {blocks: true});
            const lines = recognizedLines(data);
            const uncertain = includeLow ? rawLines(data).filter(l => Number.isFinite(l.confidence) &&
                l.confidence >= 20 && l.confidence < 50).slice(0,5)
                .map(l=>({text:l.text.trim().slice(0,72),confidence:l.confidence/100,lowConfidence:true})) : [];
            if(!candidateOnly)await readMissedLines(ocr, image, lines);
            if (captionsOnly) for (const line of lines) {
                const {x0, y0, x1, y1} = line.bbox;
                captions.push({frame: segments.length, text: line.text.trim(), lineCount: 1,
                    box: {left: x0 / image.width, right: x1 / image.width, top: y0 / image.height, bottom: y1 / image.height},
                    ...captionInk(image, line.bbox)});
            }
            const words = lines.slice(0, 5).map(l => l.text.trim().slice(0, 72));
            const label = classify ? await classify(image) : '';
            const tone = [0, 0, 0];
            for (let i = 0; i < image.data.length; i += 4)
                for (let c = 0; c < 3; ++c) tone[c] += image.data[i + c];
            const rgb = tone.map(v => Math.round(v / (image.width * image.height)));
            const high = Math.max(...rgb);
            const color = high < 65 ? '暗色' : Math.min(...rgb) > 195 ? '浅色' :
                high - Math.min(...rgb) < 28 ? '灰色' : ['暖红色', '绿色', '蓝色'][rgb.indexOf(high)];
            const segment={description: ['画面整体偏' + color, label && '图像分类候选为 ' + label,
                words.length && '可读文字为“' + words.join('、') + '”'].filter(Boolean).join('，'), ocr: words};
            if(uncertain.length){Object.assign(segment,textFrameIdentities(image));segment.ocrCandidates=uncertain}
            segments.push(segment);
        }
        process.stdout.write(JSON.stringify({segments, captions}));
    } finally { await ocr.terminate(); }
}
main().catch(error => { console.error(error.message); process.exitCode = 1; });
