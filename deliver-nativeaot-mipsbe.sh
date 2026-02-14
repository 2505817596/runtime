#!/usr/bin/env bash
set -euo pipefail

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BUILD_SCRIPT="${BUILD_SCRIPT:-${REPO_ROOT}/try-nativeaot-mipsbe-link.sh}"
PROJECT_FILE="${PROJECT_FILE:-${REPO_ROOT}/artifacts/mipsbe-dotnet-hello/src/HelloMips.csproj}"
PUBLISH_DIR="${PUBLISH_DIR:-${REPO_ROOT}/artifacts/mipsbe-link-attempt/publish}"
APP_NAME="${APP_NAME:-$(basename "${PROJECT_FILE%.csproj}")}"
APP_BIN="${PUBLISH_DIR}/${APP_NAME}"

QEMU="${QEMU:-qemu-mips-static}"
SYSROOT="${SYSROOT:-/usr/mips-linux-gnu}"
SKIP_RUN="${SKIP_RUN:-0}"

OUT_ROOT="${OUT_ROOT:-${REPO_ROOT}/artifacts/mipsbe-delivery}"
STAMP="$(date +%Y%m%d-%H%M%S)"
OUT_DIR="${OUT_ROOT}/${APP_NAME}-${STAMP}"
BUILD_LOG="${OUT_DIR}/build.log"
RUN_LOG="${OUT_DIR}/run.log"
REPORT="${OUT_DIR}/${APP_NAME}.report.txt"
RUN_SH="${OUT_DIR}/run-on-board.sh"
PACKAGE_TGZ="${OUT_DIR}/${APP_NAME}-deliver.tgz"

require_file() { [[ -f "$1" ]] || { echo "MISSING: $1" >&2; exit 1; }; }
require_cmd() { command -v "$1" >/dev/null 2>&1 || { echo "MISSING_CMD: $1" >&2; exit 1; }; }

mkdir -p "${OUT_DIR}"
require_file "${BUILD_SCRIPT}"
require_file "${PROJECT_FILE}"
require_cmd tar
require_cmd readelf

if [[ "${SKIP_RUN}" != "1" ]]; then
  require_cmd "${QEMU}"
fi

echo "[1/4] build ${APP_NAME}"
DOTNET_MIPS_SKIP_ILC_REBUILD="${DOTNET_MIPS_SKIP_ILC_REBUILD:-1}" \
  "${BUILD_SCRIPT}" "${PROJECT_FILE}" >"${BUILD_LOG}" 2>&1

require_file "${APP_BIN}"

echo "[2/4] stage delivery files"
cp -f "${APP_BIN}" "${OUT_DIR}/${APP_NAME}"
chmod +x "${OUT_DIR}/${APP_NAME}"

cat > "${RUN_SH}" <<'EOF'
#!/usr/bin/env sh
set -eu
DIR="$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)"
exec "$DIR/APP_NAME_PLACEHOLDER" "$@"
EOF
sed -i "s|APP_NAME_PLACEHOLDER|${APP_NAME}|g" "${RUN_SH}"
chmod +x "${RUN_SH}"

RUN_RC="N/A"
if [[ "${SKIP_RUN}" != "1" ]]; then
  echo "[3/4] qemu smoke run"
  set +e
  "${QEMU}" -L "${SYSROOT}" "${OUT_DIR}/${APP_NAME}" >"${RUN_LOG}" 2>&1
  RUN_RC="$?"
  set -e
else
  echo "[3/4] qemu smoke run (skipped)"
  echo "SKIPPED: SKIP_RUN=1" > "${RUN_LOG}"
fi

echo "[4/4] report + package"
{
  echo "=== NativeAOT MIPS32-BE Delivery Report ==="
  echo "DATE=$(date -Iseconds)"
  echo "PROJECT_FILE=${PROJECT_FILE}"
  echo "APP_NAME=${APP_NAME}"
  echo "APP_BIN=${OUT_DIR}/${APP_NAME}"
  echo "BUILD_SCRIPT=${BUILD_SCRIPT}"
  echo "DOTNET_MIPS_SKIP_ILC_REBUILD=${DOTNET_MIPS_SKIP_ILC_REBUILD:-1}"
  echo "QEMU=${QEMU}"
  echo "SYSROOT=${SYSROOT}"
  echo "RUN_RC=${RUN_RC}"
  echo
  echo "=== file ==="
  file "${OUT_DIR}/${APP_NAME}" || true
  echo
  echo "=== readelf -h ==="
  readelf -h "${OUT_DIR}/${APP_NAME}" || true
  echo
  echo "=== run.log ==="
  cat "${RUN_LOG}" || true
} > "${REPORT}"

tar -C "${OUT_DIR}" -czf "${PACKAGE_TGZ}" \
  "${APP_NAME}" \
  "$(basename "${RUN_SH}")" \
  "$(basename "${REPORT}")"

echo "DONE"
echo "OUT_DIR=${OUT_DIR}"
echo "APP_BIN=${OUT_DIR}/${APP_NAME}"
echo "RUN_SH=${RUN_SH}"
echo "REPORT=${REPORT}"
echo "BUILD_LOG=${BUILD_LOG}"
echo "RUN_LOG=${RUN_LOG}"
echo "PACKAGE=${PACKAGE_TGZ}"
