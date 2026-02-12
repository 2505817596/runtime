#!/usr/bin/env bash

export TOOLCHAIN_ROOT="${TOOLCHAIN_ROOT:-/home/luckfox-pico/tools/linux/toolchain/arm-rockchip830-linux-uclibcgnueabihf}"
DEFAULT_CROSS_TRIPLE="arm-rockchip830-linux-uclibcgnueabihf"
export CROSS_TRIPLE="${CROSS_TRIPLE:-$DEFAULT_CROSS_TRIPLE}"
export TOOLCHAIN_BIN="${TOOLCHAIN_ROOT}/bin"

export PATH="${TOOLCHAIN_BIN}:/snap/bin:${PATH}"

if [ ! -x "${TOOLCHAIN_BIN}/${CROSS_TRIPLE}-gcc" ]; then
    DETECTED_GCC="$(ls "${TOOLCHAIN_BIN}"/*-gcc 2>/dev/null | head -n1)"
    if [ -n "${DETECTED_GCC}" ]; then
        CROSS_TRIPLE="$(basename "${DETECTED_GCC}" -gcc)"
        export CROSS_TRIPLE
    fi
fi

export TOOLCHAIN="${CROSS_TRIPLE}"

if command -v "${CROSS_TRIPLE}-gcc" >/dev/null 2>&1; then
    export ROOTFS_DIR="$(${CROSS_TRIPLE}-gcc --print-sysroot)"
else
    export ROOTFS_DIR="${TOOLCHAIN_ROOT}/${CROSS_TRIPLE}/sysroot"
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

if [ ! -x "$CC" ]; then
    echo "ERROR: GCC not found: $CC"
    echo "Please check TOOLCHAIN_ROOT/CROSS_TRIPLE"
    return 1 2>/dev/null || exit 1
fi
