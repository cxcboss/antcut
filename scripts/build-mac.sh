#!/bin/bash
set -euo pipefail
workspace="$(cd "$(dirname "$0")/.." && pwd)"
staging=""
previous=""
cleanup() {
    if [[ -n "$previous" && ! -e "$bundle" && ! -L "$bundle" ]]; then mv "$previous" "$bundle"; fi
    if [[ -n "$staging" ]]; then rm -rf "$staging"; fi
}
trap cleanup EXIT
mode="${1:-}"
if [[ "$mode" == "--package" || "$mode" == "--release-zip" ]]; then
    export ANTCUT_MAC_MEDIA_RUNTIME="${ANTCUT_MAC_MEDIA_RUNTIME:-$HOME/Library/Caches/AntCutSDK/ffmpeg-9.0.3-arm64}"
    python3 -IB "$workspace/src/assistant/package_mac_media.py" --check
    staging="$(mktemp -d "${TMPDIR:-/tmp}/ant-package.XXXXXX")"
    build_dir="${ANT_BUILD_DIR:-$staging/build}"
else
    build_dir="${ANT_BUILD_DIR:-$workspace/build}"
fi
sdk="${ANT_QT_PREFIX:-}"
if [[ -z "$sdk" && -d "$HOME/Library/Caches/AntCutSDK/6.9.3/macos" ]]; then
    sdk="$HOME/Library/Caches/AntCutSDK/6.9.3/macos"
fi
if [[ -n "$sdk" ]]; then
    prefix="$sdk"
    deploy="$sdk/bin/macdeployqt"
    target="${ANT_MACOS_TARGET:-15.0}"
else
    brew_prefix="$(brew --prefix)"
    sdk="$brew_prefix/opt/qtbase"
    prefix="$sdk;$brew_prefix/opt/qtdeclarative;$brew_prefix/opt/qtsvg;$brew_prefix"
    deploy="$sdk/bin/macdeployqt"
    target="${ANT_MACOS_TARGET:-$(sw_vers -productVersion | cut -d. -f1-2)}"
fi
cmake -S "$workspace" -B "$build_dir" -G Ninja -DCMAKE_BUILD_TYPE=Release \
    "-DCMAKE_PREFIX_PATH=$prefix" "-DQt6_DIR=$sdk/lib/cmake/Qt6" "-DCMAKE_OSX_DEPLOYMENT_TARGET=$target" \
    "-DCMAKE_OSX_ARCHITECTURES=$(uname -m)" "-DANTCUT_RUST_TIMELINE=${ANT_RUST_TIMELINE:-OFF}" \
    "-DANTCUT_TARGET_PILOT=${ANT_RUST_TARGET:-OFF}"
grep -Fx "ANTCUT_RUST_TIMELINE:BOOL=${ANT_RUST_TIMELINE:-OFF}" "$build_dir/CMakeCache.txt"
grep -Fx "ANTCUT_TARGET_PILOT:BOOL=${ANT_RUST_TARGET:-OFF}" "$build_dir/CMakeCache.txt"
if [[ -z "$staging" ]]; then
    cmake --build "$build_dir" --parallel 6
    exit 0
fi
cmake --build "$build_dir" --target AntCut --parallel 6
staged="$staging/剪辑蚁.app"
ditto --norsrc --noextattr "$build_dir/剪辑蚁.app" "$staged"
# Remove the obsolete helper location from incremental builds. Shell resources are
# sealed by the application signature and can be unpacked without extended attributes.
rm -f "$staged/Contents/Helpers/local-vision-mac.sh"
"$deploy" "$staged" "-qmldir=$workspace/ui" "-libpath=$sdk/lib" -always-overwrite -no-strip
# The editor uses the system SQLite library. These optional network database drivers
# require third-party runtimes and are selected speculatively by macdeployqt.
drivers="$staged/Contents/PlugIns/sqldrivers"
for plugin in qsqlmimer qsqlodbc qsqlpsql; do rm -f "$drivers/lib$plugin.dylib"; done
python3 -IB "$workspace/src/assistant/package_mac_media.py" "$staged"
python3 -B "$workspace/src/assistant/package_whisper.py" "$staged" "$target"
python3 -B "$workspace/src/assistant/package_speaker_analysis.py" "$staged"
python3 -B "$workspace/src/assistant/package_edge_speech.py" "$staged"
python3 -B "$workspace/src/assistant/package_motion.py" "$staged"
ditto --norsrc --noextattr "$workspace/mac/ThirdParty/Qt" "$staged/Contents/Resources/ThirdParty/Qt"
/usr/bin/xattr -cr "$staged"
/usr/bin/codesign --force --sign - --timestamp=none "$staged/Contents/Helpers/ffmpeg"
/usr/bin/codesign --force --sign - --timestamp=none "$staged/Contents/Helpers/ffprobe"
/usr/bin/codesign --force --sign - --timestamp=none "$staged/Contents/Helpers/whisper-cli"
/usr/bin/codesign --force --sign - --timestamp=none "$staged/Contents/Helpers/SpeakerDiarization/lib/libonnxruntime.dylib"
/usr/bin/codesign --force --sign - --timestamp=none "$staged/Contents/Helpers/SpeakerDiarization/bin/sherpa-onnx-offline-speaker-diarization"
/usr/bin/codesign --force --sign - --timestamp=none "$staged/Contents/Helpers/node"
/usr/bin/codesign --force --sign - --timestamp=none "$staged/Contents/Helpers/AntAssistant"
/usr/bin/codesign --force --deep --sign - --timestamp=none "$staged"
/usr/bin/codesign --verify --deep --strict "$staged"
if [[ "$mode" == "--release-zip" ]]; then
    version=$(sed -En 's/^project\(AntCut VERSION ([0-9]+\.[0-9]+\.[0-9]+) .*/\1/p' "$workspace/CMakeLists.txt")
    [[ -n "$version" ]]
    archive_name="AntCut_${version}_macOS-arm64.zip"
    archive="$staging/$archive_name"
    /usr/bin/ditto -c -k --keepParent --norsrc --noextattr "$staged" "$archive"
    release_dir="${ANT_RELEASE_DIR:-$workspace/dist}"
    mkdir -p "$release_dir"
    mv -f "$archive" "$release_dir/$archive_name"
    printf '%s\n' "$release_dir/$archive_name"
    exit 0
fi

bundle="$workspace/剪辑蚁.app"
if [[ -e "$bundle" || -L "$bundle" ]]; then
    previous="$staging/previous.app"
    mv "$bundle" "$previous"
fi
mv "$staged" "$bundle"
if ! /usr/bin/codesign --verify --deep --strict "$bundle"; then
    # File Provider may restore this root attribute after the strictly verified bundle is moved.
    /usr/bin/xattr -d com.apple.FinderInfo "$bundle" 2>/dev/null || true
    if ! /usr/bin/codesign --verify --deep "$bundle"; then
        mv "$bundle" "$staging/incomplete.app"
        exit 1
    fi
fi
printf '%s\n' "$bundle"
