// Exercise the packaged launcher without installing software, spawning a server or downloading models.
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const {EventEmitter} = require('node:events');
const vm = require('node:vm');
const script = fs.readFileSync(process.argv[2] || path.join(__dirname, '../src/assistant/windows/vision/ollama.cjs'), 'utf8');

async function run(mode) {
    const env = {SystemRoot: 'C:\\Windows', LOCALAPPDATA: 'C:\\Users\\测试 用户\\Local',
        ProgramFiles: 'C:\\Program Files', PATH: '"D:\\工具 路径";.'};
    const files = new Set();
    const exe = 'D:\\工具 路径\\ollama.exe';
    const winget = env.LOCALAPPDATA + '\\Microsoft\\WindowsApps\\winget.exe';
    if (mode === 'install' || mode === 'install-failed') files.add(winget);
    else if (mode !== 'missing') files.add(exe);
    const calls = [];
    let running = false, shows = 0, result;
    const modules = {
        'node:path': path.win32,
        'node:fs': {statSync: file => ({isFile: () => files.has(file)}), mkdirSync() {}, openSync: () => 3, closeSync() {}},
        'node:timers/promises': {setTimeout: async () => {}},
        'node:child_process': {
            spawnSync: () => ({status: mode === 'no-shell' ? 1 : 0,
                stdout: mode === 'conflict' ? '127.0.0.1\r\n0.0.0.0' : '127.0.0.1\r\n'}),
            spawn(file, args, options) {
                assert(files.has(file));
                assert.equal(options.env.OLLAMA_HOST, '127.0.0.1:11438');
                calls.push(args[0]);
                if (args[0] === 'install' && mode === 'install') files.add(env.ProgramFiles + '\\Ollama\\ollama.exe');
                if (args[0] === 'serve') running = true;
                const child = Object.assign(new EventEmitter(), {unref() {}, exitCode: null});
                queueMicrotask(() => child.emit('close', mode === 'download' ? 1 : 0));
                return child;
            }
        }
    };
    await vm.runInNewContext(script, {
        process: {env, argv: ['node', 'ollama.cjs', 'install']},
        console: {error() {}, log: json => { result = JSON.parse(json); }},
        require: name => modules[name], AbortSignal,
        fetch: async url => ({ok: running, json: async () => {
            if (url.endsWith('/version')) return {version: 'fixture'};
            ++shows;
            return {capabilities: mode === 'no-vision' || shows < 3 ? [] : ['vision']};
        }})
    });
    return {result, calls};
}
(async () => {
    for (const [mode, state] of Object.entries({missing: 'winget_missing', 'install-failed': 'runtime_install_failed',
        conflict: 'port_conflict', 'no-shell': 'listener_check_failed', download: 'download_failed', 'no-vision': 'model_missing'})) {
        const {result, calls} = await run(mode);
        assert.equal(result.ok, false);
        assert.equal(result.state, state, mode);
        if (mode === 'conflict' || mode === 'no-shell') assert(!calls.includes('pull'));
    }
    for (const mode of ['install', 'unicode']) {
        const {result, calls} = await run(mode);
        assert.equal(result.ready, true);
        assert.deepEqual(calls, mode === 'install' ? ['install','serve','pull'] : ['serve','pull']);
    }
    console.log('Windows vision launcher simulation passed (8 cases)');
})().catch(error => { console.error(error); process.exitCode = 1; });
