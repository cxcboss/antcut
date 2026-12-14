#!/usr/bin/env bash
set -euo pipefail
# Use only an isolated clone and the matching already-built native library.
# Inputs: fixture path (packaged originals), artifact output (must be new).
here="$(cd "$(dirname "$0")/.." && pwd)"
: "${ANTCUT_SRC:?pinned 2ad8b70 native source checkout}"
: "${ANTCORE:?matching native Release libantcore.a}"
: "${ANTCUT_GAP_RUST:?matching Rust gap staticlib}"
: "${QT_SDK:?official Qt 6.9.3 SDK prefix}"
: "${SYNTHETIC_FIXTURES:?folder with story-v1, store/craft-plan.json and store/craft-source-map.json}"
: "${OUT:?fresh evidence directory}"
test ! -e "$OUT"
mkdir -p "$OUT" "$here/native-home"
cd "$here"
toolchain="${RUST_TOOLCHAIN:-1.92.0}"
cargo "+$toolchain" --version | grep -F "cargo 1.92.0" >/dev/null
cargo "+$toolchain" build --release --locked --offline
cmake -S native -B native-build-sdk -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_OSX_ARCHITECTURES=arm64 \
  -DCMAKE_OSX_DEPLOYMENT_TARGET=15.0 -DCMAKE_PREFIX_PATH="$QT_SDK" -DANTCUT_SRC="$ANTCUT_SRC" -DANTCORE="$ANTCORE" \
  -DANTCUT_GAP_RUST="$ANTCUT_GAP_RUST" -DANTCUT_TYPED_RUST="$here/target/release/libantcut_intent_contract.a"
cmake --build native-build-sdk -j2
QT_QPA_PLATFORM=offscreen HOME="$here/native-home" XDG_CACHE_HOME="$here/native-home/cache" XDG_CONFIG_HOME="$here/native-home/config" \
  ANTCUT_TYPED_PROOF_DEBUG="$OUT/mismatch.json" native-build-sdk/typed_native ffi "$here/fixtures/complex-replays.json" \
  "$SYNTHETIC_FIXTURES/story-v1" "$SYNTHETIC_FIXTURES/store-plan.json" "$SYNTHETIC_FIXTURES/store-source-map.json" \
  "$SYNTHETIC_FIXTURES/craft-plan.json" "$SYNTHETIC_FIXTURES/craft-source-map.json" "$OUT"
