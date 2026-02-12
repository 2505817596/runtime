#!/usr/bin/env bash
set -euo pipefail

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"

TOOLCHAIN_ROOT="${TOOLCHAIN_ROOT:-/home/luckfox-pico/tools/linux/toolchain/arm-rockchip830-linux-uclibcgnueabihf}"
TOOLCHAIN_BIN="${TOOLCHAIN_ROOT}/bin"
CROSS_TRIPLE="${CROSS_TRIPLE:-arm-rockchip830-linux-uclibcgnueabihf}"
TARGET_RID="${TARGET_RID:-linux-uclibc-arm}"
DOTNET_HOST="${DOTNET_HOST:-${REPO_ROOT}/.dotnet/dotnet}"
CONFIG="${CONFIG:-Release}"
JOBS="${JOBS:-16}"

MODE="${1:-all}"  # runtime | alljits | package | all

# 兼容工具链前缀自动探测
if [[ ! -x "${TOOLCHAIN_BIN}/${CROSS_TRIPLE}-gcc" ]]; then
  DETECTED_GCC="$(find "${TOOLCHAIN_BIN}" -maxdepth 1 -type f -name '*-gcc' | head -n1 || true)"
  if [[ -n "${DETECTED_GCC}" ]]; then
    CROSS_TRIPLE="$(basename "${DETECTED_GCC}" -gcc)"
  fi
fi

CC_PATH="${TOOLCHAIN_BIN}/${CROSS_TRIPLE}-gcc"
CXX_PATH="${TOOLCHAIN_BIN}/${CROSS_TRIPLE}-g++"
CDAC_TOOL="${REPO_ROOT}/artifacts/bin/coreclr/linux.arm.Release/cdac-build-tool/cdac-build-tool.dll"

if [[ ! -x "${CC_PATH}" ]]; then
  echo "ERROR: cross gcc not found: ${CC_PATH}"
  echo "Please check TOOLCHAIN_ROOT/CROSS_TRIPLE"
  exit 1
fi

if [[ ! -x "${DOTNET_HOST}" ]]; then
  echo "ERROR: dotnet host not found: ${DOTNET_HOST}"
  exit 1
fi

if ! command -v cmake >/dev/null 2>&1; then
  echo "ERROR: cmake not found in PATH"
  exit 1
fi

cmake_ver="$(cmake --version | awk 'NR==1{print $3}')"
if [[ "$(printf '%s\n' "3.26.0" "${cmake_ver}" | sort -V | head -n1)" != "3.26.0" ]]; then
  echo "WARN: cmake=${cmake_ver} < 3.26, please ensure /snap/bin is before /usr/bin"
fi

setup_target_env() {
  export PATH="${TOOLCHAIN_BIN}:/snap/bin:/usr/bin:/bin:${PATH}"
  export TOOLCHAIN="${CROSS_TRIPLE}"
  export ROOTFS_DIR="$(${CROSS_TRIPLE}-gcc --print-sysroot)"

  export CC="${CC_PATH}"
  export CXX="${CXX_PATH}"
  export CLR_CC="${CC}"
  export CLR_CXX="${CXX}"
  export AR="${TOOLCHAIN_BIN}/${CROSS_TRIPLE}-ar"
  export AS="${TOOLCHAIN_BIN}/${CROSS_TRIPLE}-as"
  export LD="${TOOLCHAIN_BIN}/${CROSS_TRIPLE}-ld"
  export NM="${TOOLCHAIN_BIN}/${CROSS_TRIPLE}-nm"
  export RANLIB="${TOOLCHAIN_BIN}/${CROSS_TRIPLE}-ranlib"
  export STRIP="${TOOLCHAIN_BIN}/${CROSS_TRIPLE}-strip"
}

setup_host_env_for_alljits() {
  unset CC CXX CLR_CC CLR_CXX
  export PATH="/snap/bin:/usr/bin:/bin:${TOOLCHAIN_BIN}:${PATH}"

  export AS=/usr/bin/as
  export AR=/usr/bin/ar
  export RANLIB=/usr/bin/ranlib
  export NM=/usr/bin/nm
  export LD=/usr/bin/ld
  export STRIP=/usr/bin/strip
}

build_runtime() {
  echo "==> [1/3] Build runtime (${TARGET_RID})"
  setup_target_env

  if [[ ! -f "${CDAC_TOOL}" ]]; then
    echo "ERROR: missing cdac build tool: ${CDAC_TOOL}"
    echo "Please run once: ./build.sh clr.tools -c release"
    exit 1
  fi

  cd "${REPO_ROOT}/src/coreclr"
  ./build-runtime.sh \
    -cmakeargs "-DFEATURE_DISTRO_AGNOSTIC_SSL=1 -DFEATURE_EVENTSOURCE_XPLAT=0" \
    -arm -release -gcc -cross -os linux -targetrid "${TARGET_RID}" \
    -cmakeargs "-DCLR_DOTNET_RID=${TARGET_RID}" \
    -cmakeargs "-DCLR_DOTNET_HOST_PATH=${DOTNET_HOST}" \
    -cmakeargs "-DCDAC_BUILD_TOOL_BINARY_PATH=${CDAC_TOOL}" \
    -cmakeargs "-DFEATURE_EVENTSOURCE_XPLAT=0" \
    -component runtime \
    -cmakeargs "-DCLR_CMAKE_RUNTIME_CORECLR=1" \
    -cmakeargs "-DCMAKE_PRODUCT_VERSION=11.0.0" \
    -cmakeargs "-DCMAKE_CONTINUOUS_INTEGRATION_BUILD=false" \
    -cmakeargs "-DCMAKE_NET_CORE_APP_CURRENT_VERSION=11.0" \
    -cmakeargs "-DCMAKE_BUILD_LIBRARIES_CONFIGURATION=${CONFIG}" \
    -cmakeargs "-DCMAKE_BUILD_RUNTIME_CONFIGURATION=${CONFIG}"
}

build_alljits() {
  echo "==> [2/3] Build alljits (host x64 cross-components)"
  setup_host_env_for_alljits

  cd "${REPO_ROOT}/src/coreclr"
  ./build-runtime.sh \
    -cmakeargs "-DFEATURE_DISTRO_AGNOSTIC_SSL=1 -DFEATURE_EVENTSOURCE_XPLAT=0 -DCLR_CROSS_COMPONENTS_BUILD=1" \
    -arm -release -gcc -os linux -hostarch x64 -hostos linux -targetrid "${TARGET_RID}" \
    -cmakeargs "-DCLR_DOTNET_RID=${TARGET_RID}" \
    -subdir x64 \
    -cmakeargs "-DCLR_DOTNET_HOST_PATH=${DOTNET_HOST}" \
    -cmakeargs "-DFEATURE_EVENTSOURCE_XPLAT=0" \
    -component alljits \
    -cmakeargs "-DCLR_CMAKE_RUNTIME_CORECLR=1" \
    -cmakeargs "-DCMAKE_PRODUCT_VERSION=11.0.0" \
    -cmakeargs "-DCMAKE_CONTINUOUS_INTEGRATION_BUILD=false" \
    -cmakeargs "-DCMAKE_NET_CORE_APP_CURRENT_VERSION=11.0" \
    -cmakeargs "-DCMAKE_BUILD_LIBRARIES_CONFIGURATION=${CONFIG}" \
    -cmakeargs "-DCMAKE_BUILD_RUNTIME_CONFIGURATION=${CONFIG}"
}

package_outputs() {
  echo "==> [3/3] Package outputs"
  cd "${REPO_ROOT}"
  mkdir -p artifacts/pkg

  PKG="artifacts/pkg/coreclr-linux-uclibc-arm-${CONFIG,,}-$(date +%Y%m%d-%H%M%S).tar.gz"
  tar -C artifacts/bin/coreclr -czf "${PKG}" linux.arm.Release
  echo "Package created: ${REPO_ROOT}/${PKG}"
}

print_run_hint() {
  cat <<'HINT'

=== ARM板运行提示 ===
1) 拷贝目录: artifacts/bin/coreclr/linux.arm.Release -> 目标机 /opt/coreclr
2) 目标机执行:
   export CORE_ROOT=/opt/coreclr
   export LD_LIBRARY_PATH=$CORE_ROOT:$CORE_ROOT/sharedFramework:$LD_LIBRARY_PATH
   $CORE_ROOT/ildasm --help
   $CORE_ROOT/ilasm --help

注: 运行普通 managed app 还需要 libs 子集(例如 System.Console.dll 等)。
HINT
}

case "${MODE}" in
  runtime)
    build_runtime
    ;;
  alljits)
    build_alljits
    ;;
  package)
    package_outputs
    ;;
  all)
    build_runtime
    build_alljits
    package_outputs
    print_run_hint
    ;;
  *)
    echo "Usage: $0 [runtime|alljits|package|all]"
    exit 1
    ;;
esac

