#!/bin/bash
set -euo pipefail
workspace="$(cd "$(dirname "$0")/.." && pwd)"
build_dir="${ANT_BUILD_DIR:-$workspace/build}"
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
    "-DCMAKE_OSX_ARCHITECTURES=$(uname -m)"
cmake --build "$build_dir" --parallel 6
if [[ "${1:-}" != "--package" ]]; then exit 0; fi

version=$(sed -En 's/^project\(AntCut VERSION ([0-9]+\.[0-9]+\.[0-9]+) .*/\1/p' "$workspace/CMakeLists.txt")
[[ -n "$version" ]]
archive_name="AntCut_${version}_macOS-arm64.zip"
out="$workspace/dist"
mkdir -p "$out"
bundle_dir="${ANT_BUNDLE_DIR:-$out}"
if [[ -z "${ANT_BUNDLE_DIR:-}" ]] && /usr/bin/xattr -p 'com.apple.fileprovider.fpfs#P' "$out" >/dev/null 2>&1; then
    key="$(printf '%s' "$workspace" | /usr/bin/shasum -a 256 | cut -c1-16)"
    bundle_dir="$HOME/Library/Caches/AntCutBuilds/$key"
fi
mkdir -p "$bundle_dir"
bundle="$bundle_dir/剪辑蚁.app"
staging="$(mktemp -d "${TMPDIR:-/tmp}/ant-package.XXXXXX")"
previous=""
previous_link=""
cleanup() {
    if [[ -n "$previous" && -d "$previous" && ! -e "$bundle" ]]; then mv "$previous" "$bundle"; fi
    if [[ -n "$previous_link" && -e "$previous_link" && ! -e "$out/剪辑蚁.app" ]]; then mv "$previous_link" "$out/剪辑蚁.app"; fi
    rm -rf "$staging"
}
trap cleanup EXIT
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
python3 "$workspace/src/assistant/package_media.py" "$staged"
python3 -B "$workspace/src/assistant/package_edge_speech.py" "$staged"
ditto --norsrc --noextattr "$workspace/mac/ThirdParty/Qt" "$staged/Contents/Resources/ThirdParty/Qt"
/usr/bin/xattr -cr "$staged"
/usr/bin/codesign --force --sign - --timestamp=none "$staged/Contents/Helpers/ffmpeg"
/usr/bin/codesign --force --sign - --timestamp=none "$staged/Contents/Helpers/node"
/usr/bin/codesign --force --sign - --timestamp=none "$staged/Contents/Helpers/AntAssistant"
/usr/bin/codesign --force --deep --sign - --timestamp=none "$staged"
/usr/bin/codesign --verify --deep --strict "$staged"
archive="$staging/$archive_name"
/usr/bin/ditto -c -k --keepParent --norsrc --noextattr "$staged" "$archive"
if [[ -e "$bundle" || -L "$bundle" ]]; then previous="$staging/previous.app"; mv "$bundle" "$previous"; fi
mv "$staged" "$bundle"
if ! /usr/bin/codesign --verify --deep --strict "$bundle"; then
    mv "$bundle" "$staging/incomplete.app"
    exit 1
fi
if [[ "$bundle_dir" != "$out" ]]; then
    if [[ -e "$out/剪辑蚁.app" || -L "$out/剪辑蚁.app" ]]; then
        previous_link="$staging/old-workspace.app"
        mv "$out/剪辑蚁.app" "$previous_link"
    fi
    ln -s "$bundle" "$out/剪辑蚁.app"
fi
mv -f "$archive" "$out/$archive_name"
printf '%s\n' "$bundle"
