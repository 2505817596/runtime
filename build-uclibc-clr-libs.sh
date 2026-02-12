#!/usr/bin/env bash
set -euo pipefail

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"

TOOLCHAIN_ROOT="${TOOLCHAIN_ROOT:-/home/luckfox-pico/tools/linux/toolchain/arm-rockchip830-linux-uclibcgnueabihf}"
TOOLCHAIN_BIN="${TOOLCHAIN_ROOT}/bin"
CROSS_TRIPLE="${CROSS_TRIPLE:-arm-rockchip830-linux-uclibcgnueabihf}"
TARGET_RID="${TARGET_RID:-linux-uclibc-arm}"
CONFIG="${CONFIG:-Release}"
FRAMEWORK_VER="${FRAMEWORK_VER:-11.0.0}"

MODE="${1:-all}"  # build | layout | package | all

if [[ ! -x "${TOOLCHAIN_BIN}/${CROSS_TRIPLE}-gcc" ]]; then
  DETECTED_GCC="$(find "${TOOLCHAIN_BIN}" -maxdepth 1 -type f -name '*-gcc' | head -n1 || true)"
  if [[ -n "${DETECTED_GCC}" ]]; then
    CROSS_TRIPLE="$(basename "${DETECTED_GCC}" -gcc)"
  fi
fi

CC_PATH="${TOOLCHAIN_BIN}/${CROSS_TRIPLE}-gcc"
CXX_PATH="${TOOLCHAIN_BIN}/${CROSS_TRIPLE}-g++"

if [[ ! -x "${CC_PATH}" ]]; then
  echo "ERROR: cross gcc not found: ${CC_PATH}"
  echo "Please check TOOLCHAIN_ROOT/CROSS_TRIPLE"
  exit 1
fi

setup_cross_env() {
  export PATH="${TOOLCHAIN_BIN}:/snap/bin:/usr/bin:/bin:${PATH}"
  export TOOLCHAIN="${CROSS_TRIPLE}"
  export ROOTFS_DIR="$(${CROSS_TRIPLE}-gcc --print-sysroot)"

  export CC="${CC_PATH}"
  export CXX="${CXX_PATH}"
  export CLR_CC="${CC}"
  export CLR_CXX="${CXX}"

  # 关键：不要把 AS/AR/LD 等全局锁成 ARM 版本，避免 host x64 阶段被污染
  unset AS AR LD NM RANLIB STRIP || true
}

check_cmake() {
  if ! command -v cmake >/dev/null 2>&1; then
    echo "ERROR: cmake not found"
    exit 1
  fi

  local ver
  ver="$(cmake --version | awk 'NR==1{print $3}')"
  if [[ "$(printf '%s\n' "3.26.0" "${ver}" | sort -V | head -n1)" != "3.26.0" ]]; then
    echo "WARN: cmake=${ver} < 3.26"
    echo "      请确保 /snap/bin 在 PATH 前面"
  fi
}

build_clr_libs() {
  echo "==> [1/3] build clr.runtime (${TARGET_RID})"
  setup_cross_env
  check_cmake

  cd "${REPO_ROOT}"
  ./build.sh -subset clr.runtime \
    -arch arm \
    -os linux-uclibc \
    -c "${CONFIG}" \
    -rc "${CONFIG}" \
    -lc "${CONFIG}" \
    -cross \
    -gcc \
    --targetrid "${TARGET_RID}" \
    --cmakeargs "-DFEATURE_DISTRO_AGNOSTIC_SSL=1 -DFEATURE_EVENTSOURCE_XPLAT=0"

  echo "==> [2/3] build libs (${TARGET_RID})"
  ./build.sh -subset libs \
    -arch arm \
    -os linux-uclibc \
    -c "${CONFIG}" \
    -rc "${CONFIG}" \
    -lc "${CONFIG}" \
    -cross \
    -gcc \
    --targetrid "${TARGET_RID}" \
    --cmakeargs "-DFEATURE_DISTRO_AGNOSTIC_SSL=1 -DFEATURE_EVENTSOURCE_XPLAT=0"
}

find_shared_source_dir() {
  local d f

  d="$(find "${REPO_ROOT}/artifacts/bin" -type d -path '*/shared/Microsoft.NETCore.App/*' | head -n1 || true)"
  if [[ -n "${d}" ]]; then
    echo "${d}"
    return 0
  fi

  d="$(find "${REPO_ROOT}/artifacts/bin" -type d -path '*/runtimes/linux-uclibc-arm/lib/*' | head -n1 || true)"
  if [[ -n "${d}" ]]; then
    echo "${d}"
    return 0
  fi

  f="$(find "${REPO_ROOT}/artifacts/bin" -type f -name 'System.Runtime.dll' | grep -v '/ref/' | head -n1 || true)"
  if [[ -n "${f}" ]]; then
    dirname "${f}"
    return 0
  fi

  return 1
}

make_layout() {
  echo "==> [3/3] assemble deploy layout"
  cd "${REPO_ROOT}"

  local coreclr_dir out_dir fx_dst shared_src
  coreclr_dir="${REPO_ROOT}/artifacts/bin/coreclr/linux.arm.${CONFIG}"
  out_dir="${REPO_ROOT}/artifacts/deploy/linux-uclibc-arm-${CONFIG,,}"
  fx_dst="${out_dir}/shared/Microsoft.NETCore.App/${FRAMEWORK_VER}"

  if [[ ! -d "${coreclr_dir}" ]]; then
    echo "ERROR: missing coreclr output: ${coreclr_dir}"
    echo "Please run build first"
    exit 1
  fi

  rm -rf "${out_dir}"
  mkdir -p "${out_dir}/coreclr" "${fx_dst}"

  cp -a "${coreclr_dir}/." "${out_dir}/coreclr/"

  shared_src="$(find_shared_source_dir || true)"
  if [[ -n "${shared_src}" ]]; then
    cp -a "${shared_src}/." "${fx_dst}/"
    echo "Using framework source: ${shared_src}"
  else
    echo "WARN: 未找到完整 shared framework 目录。"
  fi

  # 保底补齐 CoreLib
  if [[ ! -f "${fx_dst}/System.Private.CoreLib.dll" && -f "${coreclr_dir}/IL/System.Private.CoreLib.dll" ]]; then
    cp -a "${coreclr_dir}/IL/System.Private.CoreLib.dll" "${fx_dst}/"
  fi

  echo "Deploy layout: ${out_dir}"
  file "${out_dir}/coreclr/corerun" || true
  ls -la "${fx_dst}" | sed -n '1,120p'
}

make_package() {
  cd "${REPO_ROOT}"
  local deploy_root pkg
  deploy_root="artifacts/deploy/linux-uclibc-arm-${CONFIG,,}"

  if [[ ! -d "${deploy_root}" ]]; then
    echo "ERROR: missing deploy layout (${deploy_root}), run layout/all first"
    exit 1
  fi

  mkdir -p artifacts/pkg
  pkg="artifacts/pkg/dotnet-uclibc-arm-${CONFIG,,}-$(date +%Y%m%d-%H%M%S).tar.gz"
  tar -C artifacts/deploy -czf "${pkg}" "linux-uclibc-arm-${CONFIG,,}"
  echo "Package created: ${REPO_ROOT}/${pkg}"
}

print_run_hint() {
  cat <<HINT

=== 目标板运行示例 ===
# 假设你把 deploy 目录拷到 /opt/dotnet-uclibc
export CORE_ROOT=/opt/dotnet-uclibc/coreclr
export LD_LIBRARY_PATH=\$CORE_ROOT:\$CORE_ROOT/sharedFramework:\$LD_LIBRARY_PATH
export CORE_LIBRARIES=/opt/dotnet-uclibc/shared/Microsoft.NETCore.App/${FRAMEWORK_VER}

# 运行你的应用
\$CORE_ROOT/corerun /path/to/YourApp.dll

# 快速自检
\$CORE_ROOT/ildasm --help
HINT
}

case "${MODE}" in
  build)
    build_clr_libs
    ;;
  layout)
    make_layout
    ;;
  package)
    make_package
    ;;
  all)
    build_clr_libs
    make_layout
    make_package
    print_run_hint
    ;;
  *)
    echo "Usage: $0 [build|layout|package|all]"
    exit 1
    ;;
esac
