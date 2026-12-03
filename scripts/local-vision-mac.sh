#!/bin/bash
# Optional local vision for AntCut. No model download in status or start.
# stdout: one JSON record. Human-readable install progress goes to stderr.
set -u
umask 077
action=${1:-status}
host=127.0.0.1:11438
base=http://$host
model=qwen3-vl:2b
state_dir="${HOME}/Library/Application Support/剪辑蚁/本地视觉"
models_dir="${OLLAMA_MODELS:-$HOME/.ollama/models}"
manifest="$models_dir/manifests/registry.ollama.ai/library/qwen3-vl/2b"
reserve=${ANT_TEST_DISK_RESERVE_BYTES:-0}
[[ "$reserve" =~ ^[0-9]{1,15}$ ]] || reserve=0
export PATH="/opt/homebrew/bin:/usr/local/bin:/usr/bin:/bin:/usr/sbin:/sbin"
runtime=
for candidate in "$(command -v ollama 2>/dev/null || true)" /Applications/Ollama.app/Contents/Resources/ollama; do
    if [[ -n "$candidate" && -x "$candidate" ]]; then runtime=$candidate; break; fi
done
server_running=false
model_installed=false
is_ready=false

emit() {
    # state and message are fixed literals controlled by the script.
    printf '{"ok":%s,"state":"%s","message":"%s","running":%s,"installed":%s,"ready":%s,"endpoint":"%s/v1","model":"%s","port":11438}\n' \
        "$1" "$2" "$3" "$server_running" "$model_installed" "$is_ready" "$base" "$model"
}
fail() { emit false "$1" "$2"; exit 1; }
local_curl() { /usr/bin/curl --noproxy '*' --silent --fail --connect-timeout 1 --max-time 3 "$@"; }
available_bytes() {
    /bin/df -Pk "$1" | /usr/bin/awk 'END { printf "%.0f\n", $4*1024 }'
}
read_state() {
    server_running=false; model_installed=false; is_ready=false
    [[ -s "$manifest" ]] && model_installed=true
    if local_curl "$base/api/version" >/dev/null; then
        # Only reuse a local Ollama service listening exclusively on loopback.
        local listeners
        listeners=$(/usr/sbin/lsof -nP -a -iTCP:11438 -sTCP:LISTEN -Fn 2>/dev/null | /usr/bin/sed -n 's/^n//p')
        [[ "$listeners" == "$host" ]] || fail port_conflict '所选端口的监听范围不是专用回环地址'
        server_running=true
        if local_curl -H 'Content-Type: application/json' -d '{"model":"qwen3-vl:2b"}' "$base/api/show" >/dev/null; then
            model_installed=true; is_ready=true
        fi
    fi
}
ensure_server() {
    [[ "$server_running" == true ]] && return
    /bin/mkdir -p "$state_dir" || fail directory_error '无法创建本地视觉服务目录'
    OLLAMA_HOST="$host" OLLAMA_MODELS="$models_dir" OLLAMA_NO_CLOUD=1 OLLAMA_NOPRUNE=1 \
        OLLAMA_KEEP_ALIVE=5m OLLAMA_NUM_PARALLEL=1 OLLAMA_CONTEXT_LENGTH=16384 \
        /usr/bin/nohup "$runtime" serve </dev/null >>"$state_dir/ollama.log" 2>&1 &
    local pid=$! i=0
    while (( i<120 )); do
        if local_curl "$base/api/version" >/dev/null; then read_state; return; fi
        if ! kill -0 "$pid" 2>/dev/null; then fail server_error '服务启动失败，请查看本地视觉目录的 ollama.log'; fi
        /bin/sleep .25; i=$((i+1))
    done
    fail server_timeout '本地视觉服务启动超时'
}
ready() { is_ready=true; emit true ready '本地视觉可用'; exit 0; }

case "$action" in status|start|install) ;; *) fail invalid_command '支持 status、start 和 install';; esac
read_state
if [[ "$is_ready" == true ]]; then ready; fi
if [[ "$action" == status ]]; then
    if [[ -z "$runtime" ]]; then emit true runtime_missing '尚未安装 Ollama'
    elif [[ "$model_installed" != true ]]; then emit true model_missing '尚未安装视觉模型'
    else emit true stopped '视觉模型已安装，服务尚未运行'; fi
    exit 0
fi
if [[ -z "$runtime" ]]; then
    if [[ "$action" != install ]]; then fail runtime_missing '请先安装 Ollama'; fi
    brew_bin=$(command -v brew 2>/dev/null || true)
    [[ -n "$brew_bin" ]] || fail runtime_missing '请从 ollama.com/download/mac 安装 Ollama 后重试'
    (( $(available_bytes "$HOME") >= reserve+2600000000 )) || fail disk_low '可用磁盘空间不足以完成下载并保留指定余量'
    HOMEBREW_NO_AUTO_UPDATE=1 "$brew_bin" install ollama >&2 || fail runtime_install_failed 'Ollama 安装失败'
    runtime=$(command -v ollama) || fail runtime_missing '未找到 Ollama 可执行文件'
fi
if [[ "$action" == start && "$model_installed" != true ]]; then fail model_missing '请先安装视觉模型'; fi
ensure_server
[[ "$is_ready" == true ]] && ready
if [[ "$action" == start ]]; then fail model_missing '服务未找到完整的本地视觉模型'; fi

/bin/mkdir -p "$models_dir" || fail directory_error '无法创建模型目录'
work=$(/usr/bin/mktemp -d "${TMPDIR:-/tmp}/ant-local-vision.XXXXXX") || fail directory_error '无法创建临时目录'
trap '/bin/rm -rf "$work"' EXIT
/usr/bin/curl --fail --silent --show-error --max-time 30 'https://registry.ollama.ai/v2/library/qwen3-vl/manifests/2b' -o "$work/manifest" \
    || fail registry_error '无法获取官方模型清单'
total=0; missing=0; index=0
while size=$(/usr/bin/plutil -extract "layers.$index.size" raw -o - "$work/manifest" 2>/dev/null); do
    digest=$(/usr/bin/plutil -extract "layers.$index.digest" raw -o - "$work/manifest")
    [[ "$size" =~ ^[0-9]+$ && "$digest" =~ ^sha256:[a-f0-9]{64}$ ]] || fail registry_error '模型清单格式异常'
    total=$((total+size))
    [[ -f "$models_dir/blobs/${digest/:/-}" ]] || missing=$((missing+size))
    index=$((index+1))
done
(( total>0 && total<=2000000000 )) || fail model_size '模型清单超出本次 2 GB 下载上限'
(( $(available_bytes "$models_dir") >= reserve+missing+67108864 )) || fail disk_low '可用磁盘空间不足以完成下载并保留指定余量'
printf '下载官方模型 %s，清单共 %s 字节。\n' "$model" "$total" >&2
OLLAMA_HOST="$host" "$runtime" pull "$model" >&2 &
pull_pid=$!
while kill -0 "$pull_pid" 2>/dev/null; do
    if (( $(available_bytes "$models_dir") < reserve+67108864 )); then
        kill "$pull_pid" 2>/dev/null || true
        wait "$pull_pid" 2>/dev/null || true
        fail disk_low '磁盘可用空间接近保留值，已停止下载'
    fi
    /bin/sleep 1
done
wait "$pull_pid" || fail download_failed '下载或校验模型失败，可重新执行安装继续'
read_state
[[ "$is_ready" == true ]] && ready
fail model_missing '模型下载结束，但本地服务未识别模型'
