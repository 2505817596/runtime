#!/bin/sh
set -eu

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
RUNTIME_ROOT="${RUNTIME_ROOT:-$SCRIPT_DIR}"
FX_VER="${FX_VER:-11.0.0}"
APP_DLL="${APP_DLL:-/mnt/net10.0/ConsoleApp1.dll}"
MODE="${1:-check}"   # check | run

CORE_ROOT="$RUNTIME_ROOT/coreclr"
FX_DIR="$RUNTIME_ROOT/shared/Microsoft.NETCore.App/$FX_VER"
APP_DIR="$(dirname "$APP_DLL")"
APP_BASE="$(basename "$APP_DLL" .dll)"
APP_RUNTIMECONFIG="$APP_DIR/$APP_BASE.runtimeconfig.json"
APP_DEPS="$APP_DIR/$APP_BASE.deps.json"

section() { echo "\n==== $1 ===="; }

must_file() {
  if [ ! -f "$1" ]; then
    echo "MISSING: $1"
    exit 1
  fi
}

must_exec() {
  if [ ! -x "$1" ]; then
    echo "MISSING/NOT_EXECUTABLE: $1"
    exit 1
  fi
}

prepare_env() {
  export CORE_LIBRARIES="$FX_DIR"
  export LD_LIBRARY_PATH="$CORE_ROOT:$FX_DIR:/lib:/usr/lib"
  export DOTNET_SYSTEM_GLOBALIZATION_INVARIANT=1
  export COMPlus_ReadyToRun=0
  export COMPlus_EnableHWIntrinsic=0
  export COMPlus_InterpMode=3
}

check() {
  section "Paths"
  echo "RUNTIME_ROOT=$RUNTIME_ROOT"
  echo "CORE_ROOT=$CORE_ROOT"
  echo "FX_DIR=$FX_DIR"
  echo "APP_DLL=$APP_DLL"

  must_exec "$CORE_ROOT/corerun"
  must_file "$CORE_ROOT/libcoreclr.so"
  must_file "$CORE_ROOT/libclrjit.so"
  must_file "$FX_DIR/System.Private.CoreLib.dll"
  must_file "$FX_DIR/System.Runtime.dll"
  must_file "$FX_DIR/System.Console.dll"
  must_file "$APP_DLL"
  must_file "$APP_RUNTIMECONFIG"
  must_file "$APP_DEPS"

  section "RuntimeConfig"
  sed -n '1,120p' "$APP_RUNTIMECONFIG" || true

  section "Binary arch"
  if command -v file >/dev/null 2>&1; then
    file "$CORE_ROOT/corerun" "$CORE_ROOT/libcoreclr.so" "$CORE_ROOT/libclrjit.so" || true
  else
    echo "file not found"
  fi

  section "Wrong-arch .so check"
  BAD=0
  if command -v file >/dev/null 2>&1; then
    for so in "$CORE_ROOT"/*.so "$FX_DIR"/*.so; do
      [ -f "$so" ] || continue
      OUT="$(file "$so" || true)"
      echo "$OUT"
      echo "$OUT" | grep -Eq 'ELF 32-bit LSB.*ARM' || BAD=1
    done
    if [ "$BAD" -ne 0 ]; then
      echo "WARN: found non-ARM .so in runtime/framework directories"
    fi
  else
    echo "file not found, skip wrong-arch check"
  fi

  section "ABI compare (hard/soft float)"
  if command -v readelf >/dev/null 2>&1; then
    echo "-- corerun --"
    readelf -A "$CORE_ROOT/corerun" 2>/dev/null | grep -E 'Tag_CPU_arch|Tag_FP_arch|Tag_ABI_VFP_args' || true
    echo "-- libc.so.0 --"
    readelf -A /lib/libc.so.0 2>/dev/null | grep -E 'Tag_CPU_arch|Tag_FP_arch|Tag_ABI_VFP_args' || true
  else
    echo "readelf not found"
  fi

  section "ldd"
  ldd "$CORE_ROOT/corerun" || true
  ldd "$CORE_ROOT/libcoreclr.so" || true

  section "corerun --help"
  "$CORE_ROOT/corerun" --help | sed -n '1,80p' || true

  section "Run once"
  prepare_env
  "$CORE_ROOT/corerun" "$APP_DLL" || true
}

run_only() {
  prepare_env
  exec "$CORE_ROOT/corerun" "$APP_DLL"
}

case "$MODE" in
  check) check ;;
  run) run_only ;;
  *) echo "Usage: sh analyze-corerun-crash.sh [check|run]"; exit 2 ;;
esac
