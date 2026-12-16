"""Exercise both official account protocols with a temporary fake CLI and no network."""
import base64
import io
import json
import os
import shutil
import time
from pathlib import Path
import subprocess
import sys
import tempfile
import zipfile


def fake_cli():
    args = sys.argv[1:]
    mode = os.environ["ANT_FIXTURE_CASE"]
    if mode == "npm":
        assert Path(args[0]).name == "codex.js"
        args = args[1:]
    assert all(key not in os.environ for key in ("OPENAI_API_KEY", "GEMINI_API_KEY", "GOOGLE_APPLICATION_CREDENTIALS"))
    if args == ["login", "status"]:
        if mode == "logged-out":
            print("not logged in")
            sys.exit(1)
        return
    if args[0] == "exec":
        assert "--ignore-user-config" in args and "--ephemeral" in args and "read-only" in args
        assert 'approval_policy="never"' in args and "shell_tool" in args and "apps" in args and "plugins" in args
        assert args[-2:] == ["--", "-"] and Path(args[args.index("-C") + 1]).resolve() == Path.cwd()
        policy = next(arg for arg in args if arg.startswith("model_instructions_file="))
        directives = Path(json.loads(policy.split("=", 1)[1])).read_text(encoding="utf-8")
        assert "禁止调用运行时工具" in directives
        user = sys.stdin.read()
        if mode == "cancel":
            child = subprocess.Popen([sys.executable, "-c", "import time; time.sleep(30)"])
            Path(os.environ["ANT_FIXTURE_PIDS"]).write_text(json.dumps([os.getpid(), child.pid]))
            child.wait()
            return
        if mode == "tool":
            print(json.dumps({"type": "item.started", "item": {"type": "command_execution"}}))
        if mode == "image":
            paths = [Path(a.split("=", 1)[1]) for a in args if a.startswith("--image=")]
            assert [p.read_bytes() for p in paths] == [b"fixture-jpeg"]
            answer = {"approved": True, "summary": "fixture"}
        elif mode in ("probe", "wrong-probe"):
            answer = {"probe": user if mode == "probe" else "wrong"}
        else:
            assert "hello" in user
            answer = {"reply": "fixture", "commands": []}
        if mode == "stream":
            print(json.dumps({"type": "item.completed", "item": {"type": "agent_message", "text": json.dumps(answer)}}))
        else:
            Path(args[args.index("-o") + 1]).write_text(json.dumps(answer), encoding="utf-8")
        print(json.dumps({"type": "turn.completed", "usage": {"input_tokens": 23, "output_tokens": 8}}))
        return

    assert args == ["acp", "--app-data-dir", "ant-editor-acp", "--sandbox",
                    "--include-default-customizations=false", "--disable-telemetry"]
    profile = Path(os.environ["USERPROFILE"], ".gemini/ant-editor-acp/settings.json")
    settings = json.loads(profile.read_bytes())
    assert settings["agentMode"] == "plan" and "command(*)" in settings["permissions"]["deny"]

    def emit(**fields):
        print(json.dumps({"jsonrpc": "2.0", **fields}), flush=True)

    for line in sys.stdin:
        request = json.loads(line)
        method = request["method"]
        params = request["params"]
        if method == "initialize":
            assert params["clientCapabilities"] == {}
            result = {"protocolVersion": 1, "agentCapabilities": {"promptCapabilities": {"image": mode != "no-image"}}}
        elif method == "session/new":
            assert params["mcpServers"] == [] and Path(params["cwd"]).resolve() == Path.cwd()
            result = {"sessionId": "fixture"}
            if mode == "config":
                result["configOptions"] = [{"id": "model-choice", "category": "model", "type": "select"}]
        elif method == "session/set_config_option":
            assert mode == "config" and params["configId"] == "model-choice" and params["value"] == "chosen"
            result = {"configOptions": []}
        elif method == "session/set_model":
            assert mode != "config"
            assert params["modelId"] == "chosen"
            result = {}
        elif method == "session/prompt":
            parts = params["prompt"]
            assert parts[0]["type"] == "text"
            if mode == "image":
                assert parts[1] == {"type": "image", "mimeType": "image/jpeg", "data": base64.b64encode(b"fixture-jpeg").decode()}
                answer = {"approved": True, "summary": "fixture"}
            else:
                assert "hello" in parts[0]["text"]
                answer = {"reply": "fixture", "commands": []}
            if mode == "tool":
                emit(method="session/update", params={"update": {"sessionUpdate": "tool_call"}})
            elif mode == "permission":
                emit(id=99, method="session/request_permission", params={})
            emit(method="session/update", params={"update": {"sessionUpdate": "agent_message_chunk",
                 "content": {"type": "text", "text": json.dumps(answer)}}})
            result = {"stopReason": "end_turn", "usage": {"inputTokens": 23, "outputTokens": 8}}
        else:
            raise AssertionError(method)
        emit(id=request["id"], result=result)


def build_cli(folder):
    # A normal PE console executable lets the Windows worker invoke the fixture
    # through QProcess directly, with the same argv quoting as the real CLI.
    script = Path(__file__).read_text(encoding="utf-8")
    if os.name == "nt":
        from importlib.resources import files
        launcher = files("pip._vendor.distlib").joinpath("t64.exe").read_bytes()
        archive = io.BytesIO()
        with zipfile.ZipFile(archive, "w") as z:
            z.writestr("__main__.py", script)
        cli = folder / "official fixture.exe"
        cli.write_bytes(launcher + ('#!"' + sys.executable + '"\n').encode("utf-8") + archive.getvalue())
    else:
        cli = folder / "official fixture"
        cli.write_text("#!" + sys.executable + "\n" + script, encoding="utf-8")
        cli.chmod(0o700)
    return cli


def check_cancel(worker, folder, cli, env):
    from provider_envelope_fixture import seal_fixture
    import ctypes
    from ctypes import wintypes
    kernel = ctypes.WinDLL("kernel32", use_last_error=True)
    kernel.OpenProcess.argtypes = (wintypes.DWORD, wintypes.BOOL, wintypes.DWORD)
    kernel.OpenProcess.restype = wintypes.HANDLE
    kernel.WaitForSingleObject.argtypes = (wintypes.HANDLE, wintypes.DWORD)
    kernel.CloseHandle.argtypes = (wintypes.HANDLE,)
    record = folder / "cli-pids.json"
    proc = subprocess.Popen([worker], stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                            env={**env, "ANT_FIXTURE_CASE": "cancel", "ANT_FIXTURE_PIDS": str(record)})
    handles = []
    try:
        proc.stdin.write(json.dumps(seal_fixture({"op": "plan", "prompt": "hello", "connection":
                                    {"kind": "codex", "cliPath": str(cli)}})).encode())
        proc.stdin.close()
        for _ in range(150):
            if record.exists() and record.stat().st_size:
                break
            time.sleep(.05)
        for pid in json.loads(record.read_bytes()):
            handle = kernel.OpenProcess(0x100000, False, pid)  # SYNCHRONIZE
            assert handle, "Fixture process missing before cancellation"
            handles.append(handle)
    finally:
        proc.kill()
        proc.wait(timeout=5)
        try:
            assert all(kernel.WaitForSingleObject(handle, 5000) == 0 for handle in handles), "CLI survived cancellation"
        finally:
            for handle in handles:
                kernel.CloseHandle(handle)


def check(worker, folder):
    # The standalone fake CLI runs outside the repository and needs no test driver imports.
    from provider_envelope_fixture import seal_fixture
    cli = build_cli(folder)
    env = dict(os.environ, HOME=str(folder), USERPROFILE=str(folder), CODEX_HOME=str(folder / "codex-home"),
               OPENAI_API_KEY="fixture", GEMINI_API_KEY="fixture", GOOGLE_APPLICATION_CREDENTIALS="fixture",
               PATH=str(folder) + os.pathsep + os.environ["PATH"], PYTHONUTF8="1")
    def run(kind, mode, op, model=None, **request):
        connection = {"kind": kind, "cliPath": str(cli)}
        if model is not None:
            connection["model"] = model
        request = {"op": op, "connection": connection, **request}
        result = subprocess.run([worker], input=json.dumps(seal_fixture(request) if request.get("op")=="plan" else request).encode(), env={**env, "ANT_FIXTURE_CASE": mode},
                                capture_output=True, timeout=15, check=True)
        return json.loads(result.stdout)

    for provider in ("codex", "gemini"):
        name = ("codex" if provider == "codex" else "agy") + (".exe" if os.name == "nt" else "")
        shutil.copy2(cli, folder / name)
        auto = run(provider, "", "officialRuntime", connection={"kind": provider})
        assert Path(auto["cliPath"]).resolve() == (folder / name).resolve(), auto
        discovery = run(provider, "", "officialRuntime")
        assert Path(discovery["cliPath"]).resolve() == cli.resolve(), discovery
        assert "未找到" in run(provider, "", "officialRuntime",
                              connection={"kind": provider, "cliPath": str(folder / "absent.exe")})["error"]
        plan = run(provider, "stream", "plan", "chosen", prompt="hello")
        assert plan["reply"] == "fixture" and plan["usage"]["output"] == 8, plan
        rejected = run(provider, "tool", "plan", prompt="hello")
        assert "工具" in rejected["error"], rejected
        image = run(provider, "image", "reviewEditor", frameSheet=base64.b64encode(b"fixture-jpeg").decode())
        assert image["approved"] and image["visual"] and image["usage"]["input"] == 23, image
    assert run("codex", "probe", "test")["usage"]["output"] == 8
    assert "校验码" in run("codex", "wrong-probe", "test")["error"]
    assert "登录" in run("codex", "logged-out", "test")["error"]
    assert "会话连接成功" in run("gemini", "", "test")["reply"]
    assert run("gemini", "config", "plan", "chosen", prompt="hello")["usage"]["model"] == "chosen"
    assert "工具" in run("gemini", "permission", "plan", prompt="hello")["error"]
    assert "图像输入能力" in run("gemini", "no-image", "reviewEditor", frameSheet="AQ==")["error"]
    cache = folder / "codex-home/models_cache.json"
    cache.parent.mkdir()
    cache.write_text(json.dumps({"models": [{"slug": "shown"}, {"slug": "hidden", "visibility": "hide"}]}))
    assert run("codex", "", "models")["models"] == ["shown"]
    if os.name == "nt":
        npm = folder / "npm fixture"
        script = npm / "node_modules/@openai/codex/bin/codex.js"
        script.parent.mkdir(parents=True)
        script.write_text("// fixture")
        wrapper = npm / "codex.cmd"
        wrapper.write_text("@exit /b 93")
        shutil.copy2(cli, npm / "node.exe")
        via_npm = run("codex", "npm", "plan", prompt="hello", connection={"kind": "codex", "cliPath": str(wrapper)})
        assert via_npm["reply"] == "fixture", via_npm
        check_cancel(worker, folder, cli, env)


if __name__ == "__main__":
    if "ANT_FIXTURE_CASE" in os.environ:
        fake_cli()
    else:
        with tempfile.TemporaryDirectory(prefix="ant official ") as root:
            check(sys.argv[1], Path(root))
        print("Official CLI discovery, account status, text, images and tool rejection passed")
