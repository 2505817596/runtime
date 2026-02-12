#!/usr/bin/env bash
set -euo pipefail

BASE_RUNTIME_ROOT="${BASE_RUNTIME_ROOT:-/home/runtime/artifacts/uclibc-min-runtime}"
OUT_RUNTIME_ROOT="${OUT_RUNTIME_ROOT:-/home/runtime/artifacts/uclibc-r2r-runtime}"
FX_VER="${FX_VER:-11.0.0}"

CG2="${CG2:-/root/.nuget/packages/microsoft.netcore.app.crossgen2.linux-x64/11.0.0-alpha.1.26060.102/tools/crossgen2}"
JIT="${JIT:-/root/.nuget/packages/microsoft.netcore.app.crossgen2.linux-x64/11.0.0-alpha.1.26060.102/tools/libclrjit_universal_arm_x64.so}"

FX_DIR="$OUT_RUNTIME_ROOT/shared/Microsoft.NETCore.App/$FX_VER"
REFS_FILE="$OUT_RUNTIME_ROOT/.crossgen2-refs.rsp"
LOG_OK="$OUT_RUNTIME_ROOT/r2r-success.txt"
LOG_FAIL="$OUT_RUNTIME_ROOT/r2r-failed.txt"

need_file() {
  local p="$1"
  if [ ! -f "$p" ]; then
    echo "MISSING: $p" >&2
    exit 1
  fi
}

need_exec() {
  local p="$1"
  if [ ! -x "$p" ]; then
    echo "MISSING/NOT_EXECUTABLE: $p" >&2
    exit 1
  fi
}

need_exec "$CG2"
need_file "$JIT"
need_file "$BASE_RUNTIME_ROOT/coreclr/corerun"
need_file "$BASE_RUNTIME_ROOT/shared/Microsoft.NETCore.App/$FX_VER/System.Private.CoreLib.dll"

rm -rf "$OUT_RUNTIME_ROOT"
mkdir -p "$(dirname "$OUT_RUNTIME_ROOT")"
cp -a "$BASE_RUNTIME_ROOT" "$OUT_RUNTIME_ROOT"

FX_DIR="$OUT_RUNTIME_ROOT/shared/Microsoft.NETCore.App/$FX_VER"

rm -f "$REFS_FILE" "$LOG_OK" "$LOG_FAIL"
for dll in "$FX_DIR"/*.dll; do
  [ -f "$dll" ] || continue
  echo "-r:$dll" >> "$REFS_FILE"
done

tmpdir="$OUT_RUNTIME_ROOT/.r2r-tmp"
mkdir -p "$tmpdir"

total=0
ok=0
fail=0

for dll in "$FX_DIR"/*.dll; do
  [ -f "$dll" ] || continue
  base="$(basename "$dll")"
  total=$((total + 1))
  out="$tmpdir/$base"

  if "$CG2" "$dll" @"$REFS_FILE" --targetarch arm --targetos linux --jitpath "$JIT" -O --out "$out" >/dev/null 2>&1; then
    mv -f "$out" "$dll"
    ok=$((ok + 1))
    echo "$base" >> "$LOG_OK"
  else
    rm -f "$out"
    fail=$((fail + 1))
    echo "$base" >> "$LOG_FAIL"
  fi
done

rm -rf "$tmpdir" "$REFS_FILE"

echo "R2R done: total=$total ok=$ok fail=$fail"
echo "R2R success list: $LOG_OK"
if [ -f "$LOG_FAIL" ]; then
  echo "R2R fail list: $LOG_FAIL"
fi
du -sh "$OUT_RUNTIME_ROOT"

