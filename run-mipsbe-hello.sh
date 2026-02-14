#!/usr/bin/env bash
set -euo pipefail

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
OUT_DIR="${OUT_DIR:-${REPO_ROOT}/artifacts/mipsbe-hello}"
CC="${CC:-mips-linux-gnu-gcc}"
QEMU="${QEMU:-qemu-mips-static}"
SYSROOT="${SYSROOT:-$(${CC} --print-sysroot)}"
BIN="${OUT_DIR}/hello-mipsbe"
SRC="${OUT_DIR}/hello.c"

mkdir -p "${OUT_DIR}"

if [[ -z "${SYSROOT}" || "${SYSROOT}" == "/" ]]; then
  if [[ -d "/usr/mips-linux-gnu" ]]; then
    SYSROOT="/usr/mips-linux-gnu"
  fi
fi

cat > "${SRC}" <<'EOF'
#include <stdio.h>
int main(void)
{
    puts("Hello from MIPS 32-bit BE");
    return 0;
}
EOF

echo "[1/4] compile with ${CC}"
"${CC}" -O2 -o "${BIN}" "${SRC}"

echo "[2/4] binary info"
file "${BIN}" || true
readelf -h "${BIN}" | sed -n '1,22p' || true

echo "[3/4] run with ${QEMU}"
"${QEMU}" -L "${SYSROOT}" "${BIN}"

echo "[4/4] done"
echo "BIN=${BIN}"
