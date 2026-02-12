#!/bin/sh
set -eu

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
RUNTIME_ROOT="${RUNTIME_ROOT:-$SCRIPT_DIR}"
FX_VER="${FX_VER:-11.0.0}"
APP_DLL="${APP_DLL:-/mnt/net11.0/ConsoleApp1.dll}"
MODE="${1:-run}"   # run | diag
PROFILE="${PROFILE:-fast}"   # fast | safe

CORE_ROOT="$RUNTIME_ROOT/coreclr"
CORE_LIBRARIES="$RUNTIME_ROOT/shared/Microsoft.NETCore.App/$FX_VER"
APP_DIR="$(dirname "$APP_DLL")"
APP_BASE="$(basename "$APP_DLL" .dll)"
APP_RUNTIMECONFIG="$APP_DIR/$APP_BASE.runtimeconfig.json"
APP_DEPS="$APP_DIR/$APP_BASE.deps.json"

check_file() {
  if [ ! -f "$1" ]; then
    echo "MISSING: $1"
    exit 1
  fi
}

check_exec() {
  if [ ! -x "$1" ]; then
    echo "MISSING or not executable: $1"
    exit 1
  fi
}

check_exec "$CORE_ROOT/corerun"
check_file "$CORE_LIBRARIES/System.Private.CoreLib.dll"
check_file "$CORE_LIBRARIES/System.Runtime.dll"
check_file "$CORE_LIBRARIES/System.Console.dll"
check_file "$APP_DLL"
check_file "$APP_RUNTIMECONFIG"
check_file "$APP_DEPS"

export CORE_ROOT
export CORE_LIBRARIES
export LD_LIBRARY_PATH="$CORE_ROOT:$CORE_LIBRARIES:/lib:/usr/lib"
export DOTNET_SYSTEM_GLOBALIZATION_INVARIANT=1
export DOTNET_ENABLE_XPLAT_EVENTLOGGER=0

if [ "$PROFILE" = "safe" ]; then
  export DOTNET_ReadyToRun=0
  export DOTNET_EnableHWIntrinsic=0
  export DOTNET_InterpMode=3
  export COMPlus_ReadyToRun=0
  export COMPlus_EnableHWIntrinsic=0
  export COMPlus_InterpMode=3
fi

printf 'CORE_ROOT=%s\n' "$CORE_ROOT"
printf 'CORE_LIBRARIES=%s\n' "$CORE_LIBRARIES"
printf 'APP_DLL=%s\n' "$APP_DLL"
printf 'PROFILE=%s\n' "$PROFILE"

case "$MODE" in
  run)
    exec "$CORE_ROOT/corerun" "$APP_DLL"
    ;;

  diag)
    OUT_DIR="/tmp/dotnet_diag"
    mkdir -p "$OUT_DIR"

    "$CORE_ROOT/corerun" --help >"$OUT_DIR/help.txt" 2>&1 || true

    if command -v strace >/dev/null 2>&1; then
      strace -f -o "$OUT_DIR/cr.log" "$CORE_ROOT/corerun" "$APP_DLL" >"$OUT_DIR/app.txt" 2>&1 || true
      echo "diag logs: $OUT_DIR"
      echo "---- tail cr.log ----"
      tail -n 80 "$OUT_DIR/cr.log" || true
    else
      "$CORE_ROOT/corerun" "$APP_DLL" >"$OUT_DIR/app.txt" 2>&1 || true
      echo "strace not found, only app/help logs generated"
    fi

    echo "---- tail help.txt ----"
    tail -n 40 "$OUT_DIR/help.txt" || true
    echo "---- tail app.txt ----"
    tail -n 80 "$OUT_DIR/app.txt" || true
    ;;

  *)
    echo "Usage: sh run-corerun-uclibc.sh [run|diag]"
    exit 2
    ;;
esac
