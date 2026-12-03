#!/bin/bash
# Run the shipping analyzer on a real local video, using only the loopback model.
# Usage: local-vision-mac-check.sh /path/to/video [AntAssistant]
set -eu
umask 077
script_dir=$(cd "$(dirname "$0")" && pwd)
source_video=${1:?需要提供要验证的视频路径}
assistant=${2:-"$script_dir/../build/AntAssistant"}
if [[ ! -x "$assistant" && -x "$script_dir/AntAssistant" ]]; then assistant="$script_dir/AntAssistant"; fi
[[ -f "$source_video" && -x "$assistant" ]] || { echo '找不到输入视频或已构建的 AntAssistant' >&2; exit 2; }
"$script_dir/local-vision-mac.sh" start >&2
work=$(/usr/bin/mktemp -d "${TMPDIR:-/tmp}/ant-real-vision.XXXXXX")
trap '/bin/rm -rf "$work"' EXIT
# Preserve the source and remove filename hints from the analyzer input.
ext=${source_video##*.}
input="$work/input.$ext"
video_dir=$(cd "$(dirname "$source_video")" && pwd -P)
/bin/ln "$source_video" "$input" 2>/dev/null || /bin/ln -s "$video_dir/$(basename "$source_video")" "$input"
req="$work/request.json"
/usr/bin/plutil -create xml1 "$req"
/usr/bin/plutil -insert op -string analyze "$req"
/usr/bin/plutil -insert path -string "$input" "$req"
/usr/bin/plutil -insert cacheDir -string "$work/cache" "$req"
/usr/bin/plutil -insert connection -dictionary "$req"
/usr/bin/plutil -insert connection.kind -string local "$req"
/usr/bin/plutil -insert connection.vision -bool YES "$req"
/usr/bin/plutil -insert connection.visionEndpoint -string http://127.0.0.1:11438/v1 "$req"
/usr/bin/plutil -insert connection.visionModel -string qwen3-vl:2b "$req"
/usr/bin/plutil -convert json "$req"
NO_PROXY=127.0.0.1,localhost no_proxy=127.0.0.1,localhost "$assistant" <"$req" >"$work/result.json"
/bin/cat "$work/result.json"
/usr/bin/plutil -extract analysis.source raw -o - "$work/result.json" | /usr/bin/grep -Fq 'qwen3-vl:2b'
