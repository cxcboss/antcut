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
// Resolve Unicode paths directly. The directory of the running app can
// have a stale PATH after installation, and where.exe uses the console code page.
function locate(name, dirs) {
    for (const dir of [...dirs, ...(process.env.PATH || '').split(path.delimiter)]) {
        const folder = dir.trim().replace(/^"(.+)"$/, '$1');
        if (!path.isAbsolute(folder)) continue;
        const file = path.join(folder, name);
        try { if (fs.statSync(file).isFile()) return file; } catch {}
    }
}
function ollama() {
    const dirs = [path.join(appData, 'Programs', 'Ollama')];
    if (process.env.ProgramFiles) dirs.push(path.join(process.env.ProgramFiles, 'Ollama'));
    return locate('ollama.exe', dirs);
}
function failure(state, message) {
    throw Object.assign(new Error(message), {state});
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
         '$ErrorActionPreference="Stop"; [System.Net.NetworkInformation.IPGlobalProperties]::GetIPGlobalProperties().GetActiveTcpListeners() | ' +
         'Where-Object { $_.Port -eq 11438 } | ForEach-Object { $_.Address.ToString() }'],
        {encoding: 'utf8', windowsHide: true, timeout: 15000});
    if (result.status !== 0) failure('listener_check_failed', '无法核对本机画面服务端口，请检查 Windows PowerShell 是否可用');
    if (result.stdout.trim() !== '127.0.0.1')
        failure('port_conflict', '11438 端口没有独占本机回环地址，请释放端口后重试');
}
async function main() {
    if (!['install', 'start', 'status'].includes(action)) throw Error('未知的视觉模型操作');
    let running = !!(await request('/api/version'))?.version;
    if (action === 'status' && !running) return {ok: true, ready: false};
    let exe = ollama();
    if (!running && !exe) {
        if (action !== 'install') failure('runtime_missing', '请在模型连接中安装本机画面模型');
        const help = '请从 https://ollama.com/download/windows 安装 Ollama，再点击本机画面模型继续';
        const winget = locate('winget.exe', [path.join(appData, 'Microsoft', 'WindowsApps')]);
        if (!winget) failure('winget_missing', '未找到 Windows 应用安装程序。' + help);
        console.error('正在安装 Ollama 运行环境');
        await command(winget, ['install', '--id', 'Ollama.Ollama', '--exact', '--source', 'winget',
            '--accept-package-agreements', '--accept-source-agreements', '--silent', '--disable-interactivity']).catch(() => failure('runtime_install_failed', help));
        exe = ollama();
        if (!exe) failure('runtime_install_failed', '未能自动安装 Ollama。' + help);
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
            if (error) failure('server_error', '无法启动 Ollama，请核对安装和运行权限');
            await sleep(400);
            running = !!(await request('/api/version'))?.version;
            if (server.exitCode !== null && !running) break;
        }
        if (!running) failure('server_error', '本机画面服务启动失败，请检查 11438 端口和 ' + dir + ' 内的 ollama.log');
    }
    verifyListener();
    const ready = async () => {
        const capabilities = (await request('/api/show', {model}))?.capabilities;
        return Array.isArray(capabilities) && capabilities.includes('vision');
    };
    if (!(await ready())) {
        if (action === 'status') return {ok: true, ready: false};
        if (action !== 'install') failure('model_missing', '本机画面模型缺失，请在模型连接中重新安装');
        if (!exe) failure('runtime_missing', '找不到 ollama.exe，请重新安装 Ollama 后重试');
        console.error('正在下载并校验 Qwen3-VL 2B（约 1.9 GB）');
        const code = await command(exe, ['pull', model]).catch(() => -1);
        if (code !== 0) failure('download_failed', '视觉模型下载失败，请检查网络和磁盘空间后重试');
        // A completed download can precede the local service refreshing its model list.
        for (let i = 0; i < 3; ++i) {
            if (i) await sleep(1000);
            if (await ready()) break;
            if (i === 2) failure('model_missing', '模型已下载，但未确认看图能力，请检查 Ollama 版本后重试');
        }
    }
    return {ok: true, ready: true, model, endpoint: base + '/v1'};
}
main().then(result => console.log(JSON.stringify(result))).catch(e => {
    console.log(JSON.stringify({ok: false, state: e.state || 'launcher_error',
        error: e.state ? e.message : '本机画面模型启动器运行失败，请检查安装目录和访问权限'}));
    process.exitCode = 1;
});
