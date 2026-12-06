// Manage a dedicated loopback Ollama service. Frames never leave the machine.
const fs = require('node:fs');
const path = require('node:path');
const {spawn, spawnSync} = require('node:child_process');
const {setTimeout: sleep} = require('node:timers/promises');

const action = process.argv[2], model = 'qwen3-vl:2b', host = '127.0.0.1:11438', base = 'http://' + host;
const appData = process.env.LOCALAPPDATA;
const environment = {...process.env, OLLAMA_HOST: host, OLLAMA_NO_CLOUD: '1', OLLAMA_NOPRUNE: '1',
    OLLAMA_KEEP_ALIVE: '5m', OLLAMA_NUM_PARALLEL: '1', OLLAMA_CONTEXT_LENGTH: '16384'};
const windows = path.join(process.env.SystemRoot, 'System32');
function locate(name) {
    const result = spawnSync(path.join(windows, 'where.exe'), [name], {encoding: 'utf8', windowsHide: true});
    return result.status === 0 && result.stdout.trim().split(/\r?\n/).find(p => fs.existsSync(p));
}
function ollama() {
    const installed = path.join(appData, 'Programs', 'Ollama', 'ollama.exe');
    return fs.existsSync(installed) ? installed : locate('ollama.exe');
}
function command(exe, args) {
    return new Promise((resolve, reject) => {
        const child = spawn(exe, args, {env: environment, windowsHide: true, stdio: ['ignore', 'ignore', 'inherit']});
        child.once('error', reject);
        child.once('close', resolve);
    });
}
async function request(route, data) {
    try {
        const reply = await fetch(base + route, {method: data ? 'POST' : 'GET', redirect: 'error',
            signal: AbortSignal.timeout(4000), ...(data && {headers: {'content-type': 'application/json'}, body: JSON.stringify(data)})});
        return reply.ok ? await reply.json() : null;
    } catch { return null; }
}
function verifyListener() {
    const result = spawnSync(path.join(windows, 'WindowsPowerShell', 'v1.0', 'powershell.exe'),
        ['-NoProfile', '-NonInteractive', '-Command',
         'Get-NetTCPConnection -State Listen -LocalPort 11438 -ErrorAction Stop | Select-Object -ExpandProperty LocalAddress'],
        {encoding: 'utf8', windowsHide: true, timeout: 15000});
    if (result.status !== 0 || result.stdout.trim() !== '127.0.0.1')
        throw Error('11438 端口没有独占本机回环地址，请释放端口后重试');
}
async function main() {
    if (!['install', 'start', 'status'].includes(action)) throw Error('未知的视觉模型操作');
    let running = !!(await request('/api/version'))?.version;
    if (action === 'status' && !running) return {ok: true, ready: false};
    let exe = ollama();
    if (!running && !exe) {
        if (action !== 'install') throw Error('请在模型连接中安装本机画面模型');
        const help = '请从 https://ollama.com/download/windows 安装 Ollama，再点击本机画面模型继续';
        const winget = locate('winget.exe');
        if (!winget) throw Error(help);
        console.error('正在安装 Ollama 运行环境');
        const code = await command(winget, ['install', '--id', 'Ollama.Ollama', '--exact', '--source', 'winget',
            '--accept-package-agreements', '--accept-source-agreements', '--silent', '--disable-interactivity']);
        exe = ollama();
        if (code !== 0 && !exe) throw Error(help);
        if (!exe) throw Error(help);
    }
    if (!running) {
        const dir = path.join(appData, 'AntCut', 'LocalVision');
        fs.mkdirSync(dir, {recursive: true});
        const output = fs.openSync(path.join(dir, 'ollama.log'), 'a');
        const server = spawn(exe, ['serve'], {env: environment, detached: true, windowsHide: true, stdio: ['ignore', output, output]});
        fs.closeSync(output);
        let error;
        server.once('error', e => { error = e; });
        server.unref();
        for (let i = 0; i < 60 && !running; ++i) {
            if (error) throw error;
            await sleep(400);
            running = !!(await request('/api/version'))?.version;
            if (server.exitCode !== null && !running) break;
        }
        if (!running) throw Error('本机画面服务启动失败，请检查 11438 端口和 ' + dir + ' 内的 ollama.log');
    }
    verifyListener();
    const ready = async () => !!(await request('/api/show', {model}))?.capabilities?.includes('vision');
    if (!(await ready())) {
        if (action === 'status') return {ok: true, ready: false};
        if (action !== 'install') throw Error('本机画面模型缺失，请在模型连接中重新安装');
        if (!exe) throw Error('找不到 ollama.exe，请重新安装 Ollama 后重试');
        console.error('正在下载并校验 Qwen3-VL 2B（约 1.9 GB）');
        if (await command(exe, ['pull', model]) || !(await ready())) throw Error('视觉模型下载或校验失败，请检查网络、磁盘和 Ollama 版本后重试');
    }
    return {ok: true, ready: true, model, endpoint: base + '/v1'};
}
main().then(result => console.log(JSON.stringify(result))).catch(e => {
    console.log(JSON.stringify({ok: false, error: e.message})); process.exitCode = 1;
});
