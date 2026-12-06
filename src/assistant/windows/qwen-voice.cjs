// Packaged next to the voice catalog. Only the installer and the first use
// of a catalog recording access the network. User audio stays on this machine.
const fs = require('node:fs')
const path = require('node:path')
const crypto = require('node:crypto')
const { spawnSync } = require('node:child_process')

const revision = 'b7ee2e8c7459c3bea99da23e3d178125a7d1713c'
const weights = [
    ['qwen-talker-0.6b-base-Q4_K_M.gguf', 628905056, '4b468ec7b1f62b90ef4ca316c0aa57deadfd54b2cf9651703ea753cedaf04226'],
    ['qwen-tokenizer-12hz-Q8_0.gguf', 291150624, '1883beeed99348fc35e23dd225e9082f93f6f8c109330a33d935baa8acdbfd94']
]
const totalBytes = weights.reduce((sum, file) => sum + file[1], 0)
const app = path.dirname(__dirname)
const engine = path.join(app, 'Helpers', 'QwenVoice', 'qwen-tts.exe')
const ffmpeg = path.join(app, 'Helpers', 'ffmpeg.exe')
const systemBin = process.platform === 'win32' ? path.join(process.env.SystemRoot, 'System32') : '/usr/bin'
const curl = path.join(systemBin, process.platform === 'win32' ? 'curl.exe' : 'curl')
const tar = path.join(systemBin, process.platform === 'win32' ? 'tar.exe' : 'tar')

function run(program, args, options = {}) {
    const result = spawnSync(program, args, { windowsHide: true, timeout: 15 * 60 * 1000, ...options })
    if (result.error || result.status !== 0)
        throw new Error(path.basename(program) + ' 处理失败 · ' +
            (result.error?.message || result.stderr.toString().trim().slice(-350) || result.status))
    return result.stdout
}

async function digest(file) {
    const hash = crypto.createHash('sha256')
    for await (const data of fs.createReadStream(file)) hash.update(data)
    return hash.digest('hex')
}

function size(file) {
    return fs.statSync(file, { throwIfNoEntry: false })?.size || 0
}

function status(dir) {
    const stamp = path.join(dir, 'installed-' + revision)
    const installed = fs.existsSync(engine) && fs.existsSync(stamp) &&
        weights.every(([name, bytes]) => size(path.join(dir, name)) === bytes)
    return { installed, modelPath: dir, phase: installed ? '已安装' : '未安装', totalBytes }
}

function download(url, dest, args = []) {
    run(curl, ['--disable', '--fail', '--location', '--silent', '--show-error', '--retry', '2',
        '--proto', '=https', '--proto-redir', '=https', '--connect-timeout', '15', '--max-time', '1200',
        ...args, '--output', dest, url], { timeout: 21 * 60 * 1000 })
}

async function install(dir) {
    if (!fs.existsSync(engine)) throw new Error('缺少千问配音引擎，请完整解压 Windows 安装包')
    fs.mkdirSync(dir, { recursive: true })
    for (const [name, bytes, sha] of weights) {
        const dest = path.join(dir, name), part = dest + '.part'
        if (size(dest) === bytes && await digest(dest) === sha) continue
        let error
        for (const host of ['huggingface.co', 'hf-mirror.com']) {
            try {
                if (size(part) >= bytes && await digest(part) !== sha) fs.unlinkSync(part)
                if (size(part) !== bytes)
                    download('https://' + host + '/Serveurperso/Qwen3-TTS-GGUF/resolve/' + revision + '/' + name,
                        part, ['--continue-at', '-', '--max-filesize', String(bytes)])
                if (size(part) !== bytes || await digest(part) !== sha) {
                    fs.rmSync(part, { force: true })
                    throw new Error('模型校验失败，请重新下载')
                }
                fs.renameSync(part, dest)
                error = null
                break
            } catch (cause) { error = cause }
        }
        if (error) throw error
    }
    fs.writeFileSync(path.join(dir, 'installed-' + revision), revision)
    return status(dir)
}

async function presetRecording(preset, dir, work) {
    const cached = path.join(dir, preset.audioSha256 + '.wav')
    if (size(cached) && await digest(cached) === preset.audioSha256) return cached
    const archive = path.join(work, 'preset.zip')
    download('https://github.com/cxcboss/antbot-voice-models/releases/download/v1.0/' + preset.archive,
        archive, ['--max-filesize', '2000000'])
    if (await digest(archive) !== preset.archiveSha256) throw new Error('预设音色包校验失败')
    const bytes = run(tar, ['-xOf', archive, 'ref.wav'], { maxBuffer: 8 * 1024 * 1024 })
    if (crypto.hash('sha256', bytes) !== preset.audioSha256) throw new Error('预设参考录音校验失败')
    const verified = path.join(work, 'verified.wav')
    fs.writeFileSync(verified, bytes)
    fs.renameSync(verified, cached)
    return cached
}

async function synthesize(r, dir) {
    if (!status(dir).installed) throw new Error('请在「剪辑风格」安装本地千问配音模型')
    // Keep every narrow-path argument to the native engine ASCII, including
    // when the Windows user profile or the input recording has a Chinese name.
    const work = fs.mkdtempSync(path.join(dir, 'speech-'))
    try {
        let reference = r.reference, transcript = r.transcript || '', limit = 16
        if (r.voice !== 'reference') {
            const presets = JSON.parse(fs.readFileSync(path.join(__dirname, 'catalog.json'), 'utf8'))
            const preset = presets.find(v => v.backend === 'antbot' && v.id === r.voice)
            if (!preset) throw new Error('找不到所选本地音色')
            reference = await presetRecording(preset, dir, work)
            transcript = preset.referenceText
            limit = preset.excerptMs / 1000
        }
        if (!reference || !fs.existsSync(reference)) throw new Error('找不到参考录音，请重新添加')
        const pcm = run(ffmpeg, ['-nostdin', '-v', 'error', '-i', reference, '-map', '0:a:0', '-t',
            String(limit + 0.1), '-ar', '24000', '-ac', '1', '-f', 's16le', 'pipe:1'])
        const samples = pcm.subarray(0, Math.round(limit * 24000) * 2)
        if (samples.length < 48000 || !new Int16Array(samples.buffer, samples.byteOffset, samples.length / 2)
            .some(v => Math.abs(v) > 32)) throw new Error('参考录音过短或没有可用人声')
        if (r.voice === 'reference' && pcm.length > samples.length) transcript = ''
        run(ffmpeg, ['-v', 'error', '-f', 's16le', '-ar', '24000', '-ac', '1', '-i', 'pipe:0', 'ref.wav'],
            { cwd: work, input: samples })
        const args = ['--model', '../' + weights[0][0], '--codec', '../' + weights[1][0],
            '--device', 'CPU', '--lang', 'Chinese', '--ref-wav', 'ref.wav', '--seed', '42']
        if (transcript.trim()) {
            fs.writeFileSync(path.join(work, 'ref.txt'), transcript)
            args.push('--ref-text', 'ref.txt')
        }
        const parts = r.text.match(/[^。！？!?\n]{1,110}[。！？!?]*|[。！？!?]+/gu) || []
        const manifest = []
        for (const part of parts) {
            if (!part.trim()) continue
            const name = 'part-' + manifest.length + '.wav'
            run(engine, [...args, '-o', name], { cwd: work, input: Buffer.from(part), maxBuffer: 8 * 1024 * 1024 })
            manifest.push("file '" + name + "'")
        }
        if (!manifest.length) throw new Error('配音文案为空')
        fs.writeFileSync(path.join(work, 'parts.txt'), manifest.join('\n'))
        run(ffmpeg, ['-nostdin', '-v', 'error', '-f', 'concat', '-i', 'parts.txt', '-c:a', 'copy', r.output],
            { cwd: work })
        return { path: r.output }
    } finally { fs.rmSync(work, { recursive: true, force: true }) }
}

async function main() {
    const r = JSON.parse(fs.readFileSync(0, 'utf8'))
    if (r.op === 'voiceModelStatus') return status(r.dir)
    if (r.op === 'installVoiceModel') return install(r.dir)
    if (r.op === 'speak') return synthesize(r, r.dir)
    throw new Error('未知配音任务')
}

main().then(result => process.stdout.write(JSON.stringify(result))).catch(error => {
    process.stderr.write(error.message)
    process.exitCode = 1
})
