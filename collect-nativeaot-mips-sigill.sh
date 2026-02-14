#!/usr/bin/env bash
set -euo pipefail

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BIN="${BIN:-${REPO_ROOT}/artifacts/mipsbe-link-attempt/publish/HelloMips}"
SYSROOT="${SYSROOT:-/usr/mips-linux-gnu}"
OUT_DIR="${OUT_DIR:-${REPO_ROOT}/artifacts/log}"
STAMP="$(date +%Y%m%d-%H%M%S)"
REPORT="${REPORT:-${OUT_DIR}/nativeaot-mips-sigill-${STAMP}.report.txt}"
QEMU_LOG="${QEMU_LOG:-${OUT_DIR}/nativeaot-mips-sigill-${STAMP}.qemu.log}"
RUN_LOG="${RUN_LOG:-${OUT_DIR}/nativeaot-mips-sigill-${STAMP}.run.log}"
OBJDUMP="${OBJDUMP:-mips-linux-gnu-objdump}"
NM_TOOL="${NM_TOOL:-mips-linux-gnu-nm}"

mkdir -p "${OUT_DIR}"

require_cmd() {
  command -v "$1" >/dev/null 2>&1 || {
    echo "ERROR: missing command: $1" >&2
    exit 1
  }
}

require_cmd qemu-mips-static
require_cmd file
require_cmd rg
require_cmd "${OBJDUMP}"
require_cmd "${NM_TOOL}"

[[ -f "${BIN}" ]] || { echo "ERROR: missing binary: ${BIN}" >&2; exit 1; }

set +e
qemu-mips-static -L "${SYSROOT}" -d in_asm,cpu -D "${QEMU_LOG}" "${BIN}" >"${RUN_LOG}" 2>&1
RC=$?
set -e

PC_HEX="$(rg -o 'pc=0x[0-9a-fA-F]+' "${QEMU_LOG}" | tail -n 1 | cut -d= -f2 || true)"
LAST_IN="$(awk '/^IN:[[:space:]]*/{sub("^IN:[[:space:]]*",""); last=$0} END{print last}' "${QEMU_LOG}" || true)"

SYM_LINE=""
DISASM_WINDOW=""
HEX_WINDOW=""
ARM_PATTERN_COUNT=0

if [[ -n "${PC_HEX}" ]]; then
  PC_DEC=$((PC_HEX))
  START_ADDR=$((PC_DEC > 256 ? PC_DEC - 256 : 0))
  STOP_ADDR=$((PC_DEC + 256))
  SYM_LINE="$("${NM_TOOL}" -n "${BIN}" | awk -v pc="${PC_DEC}" '
    {
      if ($1 ~ /^[0-9a-fA-F]+$/) {
        addr = strtonum("0x"$1)
        if (addr <= pc) {
          hit = $0
        }
      }
    }
    END { if (hit != "") print hit; }
  ' || true)"
  DISASM_WINDOW="$("${OBJDUMP}" -d -M reg-names=32 --start-address="${START_ADDR}" --stop-address="${STOP_ADDR}" "${BIN}" || true)"
  HEX_WINDOW="$("${OBJDUMP}" -s --start-address="${START_ADDR}" --stop-address="${STOP_ADDR}" "${BIN}" || true)"
  ARM_PATTERN_COUNT="$(printf '%s\n' "${DISASM_WINDOW}" | rg -c '2de9|0df1|bde8|40f2|c0f2' || true)"
fi

{
  printf '==== NativeAOT MIPS SIGILL Report ====\n'
  printf 'DATE=%s\n' "$(date -Iseconds)"
  printf 'BIN=%s\n' "${BIN}"
  printf 'SYSROOT=%s\n' "${SYSROOT}"
  printf 'QEMU_EXIT_CODE=%s\n' "${RC}"
  printf '\n'

  printf '==== File ====\n'
  file "${BIN}" || true
  printf '\n'

  printf '==== Run Log (tail) ====\n'
  tail -n 80 "${RUN_LOG}" || true
  printf '\n'

  printf '==== QEMU Log (tail) ====\n'
  tail -n 120 "${QEMU_LOG}" || true
  printf '\n'

  printf '==== Crash Site ====\n'
  printf 'LAST_IN=%s\n' "${LAST_IN:-<none>}"
  printf 'PC_HEX=%s\n' "${PC_HEX:-<none>}"
  printf 'NEAREST_SYMBOL=%s\n' "${SYM_LINE:-<none>}"
  printf 'ARM_PATTERN_COUNT=%s\n' "${ARM_PATTERN_COUNT:-0}"
  if [[ "${ARM_PATTERN_COUNT:-0}" -ge 3 ]]; then
    printf 'HEURISTIC=managed code region likely contains ARM-style bytes, not real MIPS code\n'
  else
    printf 'HEURISTIC=no strong ARM-byte signature in sampled window\n'
  fi
  printf '\n'

  printf '==== Disassembly Window ====\n'
  printf '%s\n' "${DISASM_WINDOW}"
  printf '\n'

  printf '==== Hex Window ====\n'
  printf '%s\n' "${HEX_WINDOW}"
} > "${REPORT}"

printf 'Report written: %s\n' "${REPORT}"
printf 'QEMU log: %s\n' "${QEMU_LOG}"
printf 'Run log: %s\n' "${RUN_LOG}"
