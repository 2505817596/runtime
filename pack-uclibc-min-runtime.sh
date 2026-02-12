#!/usr/bin/env bash
set -euo pipefail

RUNTIME_CORECLR_DIR="${RUNTIME_CORECLR_DIR:-/home/runtime/artifacts/bin/coreclr/linux.arm.Release}"
RUNTIME_FX_DIR="${RUNTIME_FX_DIR:-/home/runtime/artifacts/deploy/linux-uclibc-arm-release/shared/Microsoft.NETCore.App/11.0.0}"
OUT_DIR="${OUT_DIR:-/home/runtime/artifacts/uclibc-min-runtime}"
APP_DLL="${APP_DLL:-}"
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"

need_file() {
  local f="$1"
  if [ ! -f "$f" ]; then
    echo "MISSING: $f" >&2
    exit 1
  fi
}

copy_one() {
  local src="$1"
  local dst="$2"
  need_file "$src"
  mkdir -p "$(dirname "$dst")"
  cp -f "$src" "$dst"
}

FX_DEST="$OUT_DIR/shared/Microsoft.NETCore.App/11.0.0"
CORE_DEST="$OUT_DIR/coreclr"

rm -rf "$OUT_DIR"
mkdir -p "$FX_DEST" "$CORE_DEST"

if [ -f "$SCRIPT_DIR/run-corerun-uclibc.sh" ]; then
  copy_one "$SCRIPT_DIR/run-corerun-uclibc.sh" "$OUT_DIR/run-corerun-uclibc.sh"
fi

if [ -f "$SCRIPT_DIR/analyze-corerun-crash.sh" ]; then
  copy_one "$SCRIPT_DIR/analyze-corerun-crash.sh" "$OUT_DIR/analyze-corerun-crash.sh"
fi

copy_one "$RUNTIME_CORECLR_DIR/corerun" "$CORE_DEST/corerun"
copy_one "$RUNTIME_CORECLR_DIR/libcoreclr.so" "$CORE_DEST/libcoreclr.so"
copy_one "$RUNTIME_CORECLR_DIR/libclrjit.so" "$CORE_DEST/libclrjit.so"

if [ -f "$RUNTIME_CORECLR_DIR/IL/System.Private.CoreLib.dll" ]; then
  copy_one "$RUNTIME_CORECLR_DIR/IL/System.Private.CoreLib.dll" "$FX_DEST/System.Private.CoreLib.dll"
else
  copy_one "$RUNTIME_FX_DIR/System.Private.CoreLib.dll" "$FX_DEST/System.Private.CoreLib.dll"
fi

for dll in "$RUNTIME_FX_DIR"/*.dll; do
  [ -f "$dll" ] || continue
  copy_one "$dll" "$FX_DEST/$(basename "$dll")"
done

for so in "$RUNTIME_FX_DIR"/*.so; do
  [ -f "$so" ] || continue
  copy_one "$so" "$FX_DEST/$(basename "$so")"
done

if [ -n "$APP_DLL" ]; then
  APP_DIR="$(dirname "$APP_DLL")"
  APP_BASE="$(basename "$APP_DLL" .dll)"
  copy_one "$APP_DLL" "$OUT_DIR/app/$APP_BASE.dll"
  copy_one "$APP_DIR/$APP_BASE.runtimeconfig.json" "$OUT_DIR/app/$APP_BASE.runtimeconfig.json"
  copy_one "$APP_DIR/$APP_BASE.deps.json" "$OUT_DIR/app/$APP_BASE.deps.json"
fi

chmod +x "$CORE_DEST/corerun"
[ -f "$OUT_DIR/run-corerun-uclibc.sh" ] && chmod +x "$OUT_DIR/run-corerun-uclibc.sh"
[ -f "$OUT_DIR/analyze-corerun-crash.sh" ] && chmod +x "$OUT_DIR/analyze-corerun-crash.sh"

echo "Packed: $OUT_DIR"
du -sh "$OUT_DIR"
find "$OUT_DIR" -maxdepth 4 -type f | sort
