#!/usr/bin/env bash

set -euo pipefail

export TOOLCHAIN_ROOT="${TOOLCHAIN_ROOT:-/opt/mips-toolchain}"
export CROSS_TRIPLE="${CROSS_TRIPLE:-mips-linux-uclibc}"
export TOOLCHAIN_BIN="${TOOLCHAIN_ROOT}/bin"

if [[ ! -d "${TOOLCHAIN_BIN}" ]]; then
  echo "ERROR: TOOLCHAIN_BIN not found: ${TOOLCHAIN_BIN}"
  return 1 2>/dev/null || exit 1
fi

export PATH="${TOOLCHAIN_BIN}:/snap/bin:${PATH}"

if [[ ! -x "${TOOLCHAIN_BIN}/${CROSS_TRIPLE}-gcc" ]]; then
  DETECTED_GCC="$(
    find "${TOOLCHAIN_BIN}" -maxdepth 1 -type f -name '*-gcc' \
      | rg '/([^/]*mips[^/]*-gcc)$' \
      | rg -v 'mipsel|mips64' \
      | head -n1 || true
  )"
  if [[ -n "${DETECTED_GCC}" ]]; then
    CROSS_TRIPLE="$(basename "${DETECTED_GCC}" -gcc)"
    export CROSS_TRIPLE
  fi
fi

if [[ "${CROSS_TRIPLE}" == *mipsel* ]]; then
  echo "ERROR: CROSS_TRIPLE=${CROSS_TRIPLE} is little-endian (mipsel)."
  echo "This script is for 32-bit BE MIPS only."
  return 1 2>/dev/null || exit 1
fi

if [[ "${CROSS_TRIPLE}" == *mips64* ]]; then
  echo "ERROR: CROSS_TRIPLE=${CROSS_TRIPLE} is mips64."
  echo "This script is for 32-bit BE MIPS only."
  return 1 2>/dev/null || exit 1
fi

export TOOLCHAIN="${CROSS_TRIPLE}"
export TARGET_BUILD_ARCH="mips"
export TARGET_RID="${TARGET_RID:-linux-mips}"

if command -v "${CROSS_TRIPLE}-gcc" >/dev/null 2>&1; then
  export ROOTFS_DIR="$(${CROSS_TRIPLE}-gcc --print-sysroot)"
fi

export CC="${TOOLCHAIN_BIN}/${CROSS_TRIPLE}-gcc"
export CXX="${TOOLCHAIN_BIN}/${CROSS_TRIPLE}-g++"
export CLR_CC="${CC}"
export CLR_CXX="${CXX}"
export AR="${TOOLCHAIN_BIN}/${CROSS_TRIPLE}-ar"
export AS="${TOOLCHAIN_BIN}/${CROSS_TRIPLE}-as"
export LD="${TOOLCHAIN_BIN}/${CROSS_TRIPLE}-ld"
export NM="${TOOLCHAIN_BIN}/${CROSS_TRIPLE}-nm"
export RANLIB="${TOOLCHAIN_BIN}/${CROSS_TRIPLE}-ranlib"
export STRIP="${TOOLCHAIN_BIN}/${CROSS_TRIPLE}-strip"

if [[ ! -x "${CC}" ]]; then
  echo "ERROR: GCC not found: ${CC}"
  echo "Please check TOOLCHAIN_ROOT/CROSS_TRIPLE"
  return 1 2>/dev/null || exit 1
fi

echo "Configured MIPS 32-bit BE toolchain:"
echo "  TOOLCHAIN_ROOT=${TOOLCHAIN_ROOT}"
echo "  CROSS_TRIPLE=${CROSS_TRIPLE}"
echo "  CC=${CC}"
if [[ -n "${ROOTFS_DIR:-}" ]]; then
  echo "  ROOTFS_DIR=${ROOTFS_DIR}"
fi
