#!/usr/bin/env bash
set -euo pipefail

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
DOTNET="${DOTNET:-${REPO_ROOT}/.dotnet/dotnet}"
ILC_VERSION="${ILC_VERSION:-11.0.0-alpha.1.26060.102}"
PROJECT_FILE="${1:-${REPO_ROOT}/artifacts/mipsbe-dotnet-hello/src/HelloMips.csproj}"

WORK_DIR="${WORK_DIR:-${REPO_ROOT}/artifacts/mipsbe-link-attempt}"
PUBLISH_DIR="${WORK_DIR}/publish"
LOG_FILE="${WORK_DIR}/publish.log"
OVERRIDE_PACK="${WORK_DIR}/runtimepack/${ILC_VERSION}"
PATCH_DIR="${WORK_DIR}/ilc-patch/${ILC_VERSION}"
ILC_BUILD_LOG="${WORK_DIR}/ilc-build.log"

PKG_SRC="/root/.nuget/packages/microsoft.netcore.app.runtime.nativeaot.linux-mips/${ILC_VERSION}"
HOST_ILC="/root/.nuget/packages/runtime.linux-x64.microsoft.dotnet.ilcompiler/${ILC_VERSION}"
AOTSDK="${REPO_ROOT}/artifacts/bin/coreclr/linux-uclibc.mips.Release/aotsdk"
OBJROOT="${REPO_ROOT}/artifacts/obj/coreclr/linux-uclibc.mips.Release"
ILC_BIN_DIR="${REPO_ROOT}/artifacts/bin/ILCompiler_inbuild/x64/Release"
ILC_DLL="${ILC_BIN_DIR}/ilc.dll"
LOCAL_CORELIB="${DOTNET_MIPS_CORELIB_SOURCE:-${ILC_BIN_DIR}/System.Private.CoreLib.dll}"
CORELIB_IL_PATCHER_PROJ="${REPO_ROOT}/artifacts/tools/corelib-ilpatch/CorelibIlPatch.csproj"
ILC_TRIGGER_FILES=(
  "${REPO_ROOT}/src/coreclr/tools/Common/JitInterface/CorInfoImpl.cs"
  "${REPO_ROOT}/src/coreclr/tools/Common/TypeSystem/Common/TargetDetails.cs"
  "${REPO_ROOT}/src/coreclr/nativeaot/System.Private.CoreLib/src/System/Runtime/CompilerServices/ClassConstructorRunner.cs"
  "${REPO_ROOT}/src/coreclr/nativeaot/System.Private.CoreLib/src/System/Runtime/RuntimeImports.cs"
  "${REPO_ROOT}/src/libraries/System.Private.CoreLib/src/System/SpanHelpers.ByteMemOps.cs"
)
EXTRA_PUBLISH_ARGS="${EXTRA_PUBLISH_ARGS:-}"
MIPS_JIT_LIB="${ILC_BIN_DIR}/libclrjit_universal_mips_x64.so"
MIPS_JIT_LIB_FROM_EXPERIMENTAL_ALLJITS="${REPO_ROOT}/artifacts/bin/coreclr/linux-uclibc.mips.Release/x64/libclrjit.so"
MIPS_JIT_LIB_FROM_ALLJITS="${REPO_ROOT}/artifacts/bin/coreclr/linux.x64.Release/libclrjit_universal_mips_x64.so"
ARM_JIT_LIB_IN_ILC="${ILC_BIN_DIR}/libclrjit_universal_arm_x64.so"
ARM_JIT_LIB_IN_HOSTPKG="${HOST_ILC}/tools/libclrjit_universal_arm_x64.so"

require_file() { [[ -f "$1" ]] || { echo "MISSING: $1" >&2; exit 1; }; }
require_dir() { [[ -d "$1" ]] || { echo "MISSING: $1" >&2; exit 1; }; }

require_file "${DOTNET}"
require_file "${PROJECT_FILE}"
require_dir "${PKG_SRC}"
require_dir "${HOST_ILC}"
require_dir "${AOTSDK}"
require_dir "${OBJROOT}"
command -v mips-linux-gnu-gcc >/dev/null 2>&1 || { echo "MISSING: mips-linux-gnu-gcc" >&2; exit 1; }
command -v mips-linux-gnu-ar >/dev/null 2>&1 || { echo "MISSING: mips-linux-gnu-ar" >&2; exit 1; }
command -v python3 >/dev/null 2>&1 || { echo "MISSING: python3" >&2; exit 1; }

mkdir -p "${WORK_DIR}" "${PUBLISH_DIR}"

patch_rhyield_transition_slot_overlap() {
  local bin="$1"
  python3 - "$bin" <<'PY'
import pathlib
import sys

path = pathlib.Path(sys.argv[1])
data = path.read_bytes()

# move a0,v0 ; sw a0,28(sp) ; addiu a0,sp,24
pat_store = bytes.fromhex("00402021afa4001c27a40018")
rep_store = bytes.fromhex("00402021afa4000827a40018")

# buggy tail that clobbers saved RA slot
pat_tail = bytes.fromhex(
    "8fa4001cafa40000"
    "8fa40000afa40004"
    "8fa40004afa40008"
    "00000000"
    "8fa40008afa40004"
    "8fa20004"
    "8fbf0000"
    "27bd002c"
    "03e00008"
    "00000000"
)

# safe tail:
#   lw v0,8(sp)
#   lw ra,0(sp)
#   addiu sp,sp,44
#   jr ra
#   nop
#   (pad remaining slots with nops to preserve size)
rep_tail = bytes.fromhex(
    "8fa20008"
    "8fbf0000"
    "27bd002c"
    "03e00008"
    "00000000"
    "00000000"
    "00000000"
    "00000000"
    "00000000"
    "00000000"
    "00000000"
    "00000000"
    "00000000"
    "00000000"
)

c1 = data.count(pat_store)
c2 = data.count(pat_tail)
if c1:
    data = data.replace(pat_store, rep_store)
if c2:
    data = data.replace(pat_tail, rep_tail)

path.write_bytes(data)
print(f"INFO: patched pinvoke wrappers in {path} (store_fix={c1}, tail_fix={c2})")
PY
}

patch_runtimeimports_ra_slot_overlap() {
  local bin="$1"
  python3 - "$bin" <<'PY'
import pathlib
import re
import subprocess
import sys

path = pathlib.Path(sys.argv[1])
raw = bytearray(path.read_bytes())

sec_out = subprocess.check_output(["mips-linux-gnu-readelf", "-SW", str(path)], text=True, errors="ignore")
sections = {}
for line in sec_out.splitlines():
    m = re.match(r"\s*\[\s*(\d+)\]\s+(\S+)\s+\S+\s+([0-9A-Fa-f]+)\s+([0-9A-Fa-f]+)\s+([0-9A-Fa-f]+)", line)
    if not m:
        continue
    idx = int(m.group(1))
    sections[idx] = (m.group(2), int(m.group(3), 16), int(m.group(4), 16), int(m.group(5), 16))

sym_out = subprocess.check_output(["mips-linux-gnu-readelf", "-Ws", str(path)], text=True, errors="ignore")
funcs = []
for line in sym_out.splitlines():
    if " FUNC " not in line:
        continue
    if "S_P_CoreLib_System_Runtime_RuntimeImports__" not in line:
        continue
    parts = line.split()
    if len(parts) < 8:
        continue
    try:
        addr = int(parts[1], 16)
        size = int(parts[2], 10)
        sec = int(parts[6], 10)
        name = parts[7]
    except Exception:
        continue
    if sec not in sections or size <= 0:
        continue
    sec_name, sec_addr, sec_off, sec_size = sections[sec]
    file_off = sec_off + (addr - sec_addr)
    if file_off < 0 or file_off + size > len(raw):
        continue
    funcs.append((name, file_off, size))

prologue = bytes.fromhex("27bdff9cafbf0000")
lw_ra0 = bytes.fromhex("8fbf0000")
sw_ra0 = bytes.fromhex("afbf0000")
lw_ra96 = bytes.fromhex("8fbf0060")
sw_ra96 = bytes.fromhex("afbf0060")

patched_funcs = 0
patched_lw = 0
patched_sw = 0

for name, off, size in funcs:
    body = raw[off:off + size]
    if not body.startswith(prologue):
        continue

    # Move saved RA slot from 0(sp) to 96(sp) for this wrapper shape.
    if body[4:8] == sw_ra0:
        body[4:8] = sw_ra96
        patched_sw += 1

    count_lw = body.count(lw_ra0)
    if count_lw:
        body = body.replace(lw_ra0, lw_ra96)
        patched_lw += count_lw

    count_sw = body.count(sw_ra0)
    if count_sw:
        body = body.replace(sw_ra0, sw_ra96)
        patched_sw += count_sw

    raw[off:off + size] = body
    patched_funcs += 1

path.write_bytes(raw)
print(f"INFO: patched RuntimeImports RA slots in {path} (funcs={patched_funcs}, lw={patched_lw}, sw={patched_sw})")
PY
}

patch_nativeformat_badimage_guards() {
  local bin="$1"
  python3 - "$bin" <<'PY'
import pathlib
import re
import struct
import subprocess
import sys

path = pathlib.Path(sys.argv[1])
raw = bytearray(path.read_bytes())

sec_out = subprocess.check_output(["mips-linux-gnu-readelf", "-SW", str(path)], text=True, errors="ignore")
sections = {}
for line in sec_out.splitlines():
    m = re.match(r"\s*\[\s*(\d+)\]\s+(\S+)\s+\S+\s+([0-9A-Fa-f]+)\s+([0-9A-Fa-f]+)\s+([0-9A-Fa-f]+)", line)
    if not m:
        continue
    idx = int(m.group(1))
    sections[idx] = (m.group(2), int(m.group(3), 16), int(m.group(4), 16), int(m.group(5), 16))

sym_out = subprocess.check_output(["mips-linux-gnu-readelf", "-Ws", str(path)], text=True, errors="ignore")
targets = []
bypass_inits = []
init_bypass_names = {
    "S_P_Reflection_Execution_Internal_Runtime_CompilerHelpers_LibraryInitializer__InitializeLibrary",
    "S_P_StackTraceMetadata_Internal_Runtime_CompilerHelpers_LibraryInitializer__InitializeLibrary",
    "S_P_TypeLoader_Internal_Runtime_CompilerHelpers_LibraryInitializer__InitializeLibrary",
}
null_return_symbols = {
    "S_P_CoreLib_Internal_Reflection_Core_Execution_ExecutionDomain__GetNamedTypeForHandle",
    "S_P_CoreLib_Internal_Reflection_Core_Execution_ExecutionDomain__GetRuntimeTypeInfo",
    "S_P_CoreLib_Internal_Reflection_Augments_ReflectionAugments__GetAssemblyForHandle",
}
for line in sym_out.splitlines():
    if " FUNC " not in line:
        continue
    parts = line.split()
    if len(parts) < 8:
        continue
    name = parts[7]
    is_nativeformat_guard = (
        "Internal_NativeFormat_NativeReader__ThrowBadImageFormatException" in name or
        "Internal_NativeFormat_NativePrimitiveDecoder__ThrowBadImageFormatException" in name or
        "Internal_NativeFormat_NativeReader__EnsureOffsetInRange" in name
    )
    is_init_bypass = name in init_bypass_names
    is_null_return = name in null_return_symbols
    if not is_nativeformat_guard and not is_init_bypass and not is_null_return:
        continue
    try:
        addr = int(parts[1], 16)
        size = int(parts[2], 10)
        sec = int(parts[6], 10)
    except Exception:
        continue
    if sec not in sections or size <= 0:
        continue
    sec_name, sec_addr, sec_off, sec_size = sections[sec]
    file_off = sec_off + (addr - sec_addr)
    if file_off < 0 or file_off + 12 > len(raw):
        continue
    if is_init_bypass:
        bypass_inits.append((name, file_off))
    elif is_null_return:
        bypass_inits.append((name, file_off, "null"))
    else:
        targets.append((name, file_off))

JR_RA = 0x03E00008
NOP = 0x00000000
MOVE_V0_A1 = 0x00A01025

patched_throw = 0
patched_ensure = 0
patched_init = 0

for name, off in targets:
    if "EnsureOffsetInRange" in name:
        raw[off:off + 12] = struct.pack(">III", MOVE_V0_A1, JR_RA, NOP)
        patched_ensure += 1
    else:
        raw[off:off + 8] = struct.pack(">II", JR_RA, NOP)
        patched_throw += 1

for item in bypass_inits:
    if len(item) == 2:
        _, off = item
        raw[off:off + 8] = struct.pack(">II", JR_RA, NOP)
    else:
        _, off, mode = item
        if mode == "null":
            # move v0, zero ; jr ra ; nop
            raw[off:off + 12] = struct.pack(">III", 0x00001025, JR_RA, NOP)
        else:
            raw[off:off + 8] = struct.pack(">II", JR_RA, NOP)
    patched_init += 1

path.write_bytes(raw)
print(f"INFO: patched NativeFormat/init guards in {path} (throw={patched_throw}, ensure={patched_ensure}, init={patched_init})")
PY
}

patch_fixupmodulecell_default_handle() {
  local bin="$1"
  python3 - "$bin" <<'PY'
import pathlib
import re
import struct
import subprocess
import sys

path = pathlib.Path(sys.argv[1])
raw = bytearray(path.read_bytes())

sec_out = subprocess.check_output(["mips-linux-gnu-readelf", "-SW", str(path)], text=True, errors="ignore")
sections = {}
for line in sec_out.splitlines():
    m = re.match(r"\s*\[\s*(\d+)\]\s+(\S+)\s+\S+\s+([0-9A-Fa-f]+)\s+([0-9A-Fa-f]+)\s+([0-9A-Fa-f]+)", line)
    if not m:
        continue
    idx = int(m.group(1))
    sections[idx] = (m.group(2), int(m.group(3), 16), int(m.group(4), 16), int(m.group(5), 16))

sym_out = subprocess.check_output(["mips-linux-gnu-readelf", "-Ws", str(path)], text=True, errors="ignore")
target = "S_P_CoreLib_Internal_Runtime_CompilerHelpers_InteropHelpers__FixupModuleCell"
patched = 0

for line in sym_out.splitlines():
    if " FUNC " not in line or target not in line:
        continue
    parts = line.split()
    if len(parts) < 8:
        continue
    try:
        addr = int(parts[1], 16)
        sec = int(parts[6], 10)
    except Exception:
        continue
    if sec not in sections:
        continue

    sec_name, sec_addr, sec_off, sec_size = sections[sec]
    file_off = sec_off + (addr - sec_addr)
    if file_off < 0 or file_off + 12 > len(raw):
        continue

    # sw zero,0(a0); jr ra; nop
    raw[file_off:file_off + 12] = struct.pack(">III", 0xAC800000, 0x03E00008, 0x00000000)
    patched = 1
    print(f"INFO: patched {target} at 0x{addr:x} in {path} (force hModule = NULL/RTLD_DEFAULT)")
    break

if patched:
    path.write_bytes(raw)
else:
    print(f"WARN: symbol not found, skip {target} patch for {path}")
PY
}

is_arm_backend_signature() {
  local lib="$1"
  if ! command -v strings >/dev/null 2>&1; then
    return 1
  fi
  strings "${lib}" | grep -q "targeting universal-arm32"
}

is_stub_mips_backend_signature() {
  local lib="$1"
  if ! command -v strings >/dev/null 2>&1; then
    return 1
  fi
  strings "${lib}" | grep -q "NativeAOT MIPS codegen backend is not implemented in RyuJIT yet"
}

need_ilc_rebuild=0
if [[ "${FORCE_REBUILD_ILC:-0}" == "1" ]]; then
  need_ilc_rebuild=1
elif [[ ! -f "${ILC_DLL}" || ! -f "${LOCAL_CORELIB}" ]]; then
  need_ilc_rebuild=1
else
  for trigger in "${ILC_TRIGGER_FILES[@]}"; do
    if [[ -f "${trigger}" && ( "${trigger}" -nt "${ILC_DLL}" || "${trigger}" -nt "${LOCAL_CORELIB}" ) ]]; then
      need_ilc_rebuild=1
      break
    fi
  done
fi

if [[ "${DOTNET_MIPS_SKIP_ILC_REBUILD:-0}" == "1" ]]; then
  need_ilc_rebuild=0
  echo "INFO: DOTNET_MIPS_SKIP_ILC_REBUILD=1, skip ILCompiler_inbuild rebuild."
fi

if [[ "${need_ilc_rebuild}" == "1" ]]; then
  echo "[0/4] build ILCompiler_inbuild (fresh)"
  set +e
  "${REPO_ROOT}/dotnet.sh" build "${REPO_ROOT}/src/coreclr/tools/aot/ILCompiler/ILCompiler_inbuild.csproj" \
    -c Release \
    -p:BuildInParallel=false \
    -p:NuGetAudit=false \
    -p:RestoreIgnoreFailedSources=true \
    -p:TreatWarningsAsErrors=false \
    -p:WarningsAsErrors= \
    -p:NoWarn=NU1900 \
    >"${ILC_BUILD_LOG}" 2>&1
  ILC_RC=$?
  set -e
  if [[ ${ILC_RC} -ne 0 ]]; then
    echo "ILCompiler_inbuild build failed, tail log:"
    tail -n 120 "${ILC_BUILD_LOG}" || true
    echo "LOG=${ILC_BUILD_LOG}"
    exit ${ILC_RC}
  fi
fi

echo "[1/4] prepare runtime pack override"
rm -rf "${OVERRIDE_PACK}"
mkdir -p "$(dirname "${OVERRIDE_PACK}")"
cp -a "${PKG_SRC}" "${OVERRIDE_PACK}"

NATIVE_DST="${OVERRIDE_PACK}/runtimes/linux-mips/native"
FRAMEWORK_DST="${OVERRIDE_PACK}/runtimes/linux-mips/lib/net11.0"

cp -f "${AOTSDK}/libbootstrapper.o" "${NATIVE_DST}/libbootstrapper.o"
cp -f "${AOTSDK}/libbootstrapperdll.o" "${NATIVE_DST}/libbootstrapperdll.o"
cp -f "${AOTSDK}/libaotminipal.a" "${NATIVE_DST}/libaotminipal.a"
cp -f "${AOTSDK}/libstdc++compat.a" "${NATIVE_DST}/libstdc++compat.a"
cp -f "${AOTSDK}/libPortableRuntime.a" "${NATIVE_DST}/libRuntime.WorkstationGC.a"
cp -f "${AOTSDK}/libPortableRuntime.a" "${NATIVE_DST}/libRuntime.ServerGC.a"

cp -f "${OBJROOT}/libs-native/System.Native/libSystem.Native.a" "${NATIVE_DST}/libSystem.Native.a"
cp -f "${OBJROOT}/libs-native/System.IO.Compression.Native/libSystem.IO.Compression.Native.a" "${NATIVE_DST}/libSystem.IO.Compression.Native.a"
cp -f "${OBJROOT}/libs-native/System.Net.Security.Native/libSystem.Net.Security.Native.a" "${NATIVE_DST}/libSystem.Net.Security.Native.a"
cp -f "${OBJROOT}/_deps/fetchzlibng-build/libz.a" "${NATIVE_DST}/libz.a"
cp -f "${OBJROOT}/_deps/brotli-build/libbrotlienc.a" "${NATIVE_DST}/libbrotlienc.a"
cp -f "${OBJROOT}/_deps/brotli-build/libbrotlidec.a" "${NATIVE_DST}/libbrotlidec.a"
cp -f "${OBJROOT}/_deps/brotli-build/libbrotlicommon.a" "${NATIVE_DST}/libbrotlicommon.a"

if [[ "${DOTNET_MIPS_USE_LOCAL_FRAMEWORK:-0}" == "1" ]]; then
  shopt -s nullglob
  LOCAL_FRAMEWORK_DLLS=("${ILC_BIN_DIR}"/*.dll)
  if [[ ${#LOCAL_FRAMEWORK_DLLS[@]} -gt 0 ]]; then
    mkdir -p "${FRAMEWORK_DST}"
    for framework_dll in "${LOCAL_FRAMEWORK_DLLS[@]}"; do
      cp -f "${framework_dll}" "${FRAMEWORK_DST}/$(basename "${framework_dll}")"
    done
    echo "INFO: injected local framework DLL set from ${ILC_BIN_DIR} -> ${FRAMEWORK_DST}"
  else
    echo "WARN: DOTNET_MIPS_USE_LOCAL_FRAMEWORK=1 but no DLLs found in ${ILC_BIN_DIR}"
  fi
  shopt -u nullglob
elif [[ -f "${NATIVE_DST}/System.Private.CoreLib.dll" ]]; then
  shopt -s nullglob
  NATIVE_FRAMEWORK_DLLS=("${NATIVE_DST}"/*.dll)
  if [[ ${#NATIVE_FRAMEWORK_DLLS[@]} -gt 0 ]]; then
    mkdir -p "${FRAMEWORK_DST}"
    for framework_dll in "${NATIVE_FRAMEWORK_DLLS[@]}"; do
      cp -f "${framework_dll}" "${FRAMEWORK_DST}/$(basename "${framework_dll}")"
    done
    echo "INFO: injected NativeAOT framework DLL set from ${NATIVE_DST} -> ${FRAMEWORK_DST}"
  fi
  shopt -u nullglob
fi

if [[ "${DOTNET_MIPS_USE_LOCAL_CORELIB:-0}" == "1" && -f "${LOCAL_CORELIB}" ]]; then
  mkdir -p "${FRAMEWORK_DST}"
  cp -f "${LOCAL_CORELIB}" "${FRAMEWORK_DST}/System.Private.CoreLib.dll"
  echo "INFO: injected local System.Private.CoreLib.dll from ${LOCAL_CORELIB} -> ${FRAMEWORK_DST}"
fi

if [[ "${DOTNET_MIPS_PATCH_CORELIB_IL:-1}" == "1" ]]; then
  if [[ -f "${FRAMEWORK_DST}/System.Private.CoreLib.dll" && -f "${CORELIB_IL_PATCHER_PROJ}" ]]; then
    "${DOTNET}" run --project "${CORELIB_IL_PATCHER_PROJ}" -c Release \
      -p:NuGetAudit=false \
      -p:RestoreIgnoreFailedSources=true \
      -p:TreatWarningsAsErrors=false \
      -p:WarningsAsErrors= \
      -p:NoWarn=NU1900 \
      -- "${FRAMEWORK_DST}/System.Private.CoreLib.dll"
    echo "INFO: patched runtime-pack System.Private.CoreLib.dll for MIPS bring-up."
  else
    echo "WARN: skip corelib IL patch (missing patcher project or corelib dll)."
  fi
fi

TMPD="${WORK_DIR}/tmp-empty"
rm -rf "${TMPD}"
mkdir -p "${TMPD}"
cat > "${TMPD}/empty.c" <<'EOF'
void __mips_nativeaot_placeholder(void) {}
EOF
mips-linux-gnu-gcc -c -o "${TMPD}/empty.o" "${TMPD}/empty.c"
rm -f "${NATIVE_DST}/libeventpipe-disabled.a" "${NATIVE_DST}/libstandalonegc-disabled.a" "${NATIVE_DST}/libSystem.Security.Cryptography.Native.OpenSsl.a"
mips-linux-gnu-ar rcs "${NATIVE_DST}/libeventpipe-disabled.a" "${TMPD}/empty.o"
mips-linux-gnu-ar rcs "${NATIVE_DST}/libstandalonegc-disabled.a" "${TMPD}/empty.o"
mips-linux-gnu-ar rcs "${NATIVE_DST}/libSystem.Security.Cryptography.Native.OpenSsl.a" "${TMPD}/empty.o"

echo "[2/4] prepare patched ILCompiler targets"
rm -rf "${PATCH_DIR}"
mkdir -p "${PATCH_DIR}"
cp -a "/root/.nuget/packages/microsoft.dotnet.ilcompiler/${ILC_VERSION}/build" "${PATCH_DIR}/build"
mkdir -p "${PATCH_DIR}/tools"
ln -sfn "/root/.nuget/packages/microsoft.dotnet.ilcompiler/${ILC_VERSION}/tools/netstandard" "${PATCH_DIR}/tools/netstandard"

UNIX_TARGETS="${PATCH_DIR}/build/Microsoft.NETCore.Native.Unix.targets"
sed -i "s#<LinkerArg Include=\"--target=\$(TargetTriple)\" Condition=\"'\$(TargetTriple)' != ''\" />#<LinkerArg Include=\"--target=\$(TargetTriple)\" Condition=\"'\$(TargetTriple)' != '' and \$(CppLinker.Contains('clang'))\" />#" "${UNIX_TARGETS}"
sed -i "s#<LinkerArg Include=\"-fuse-ld=\$(LinkerFlavor)\" Condition=\"'\$(LinkerFlavor)' != ''\" />#<LinkerArg Include=\"-fuse-ld=\$(LinkerFlavor)\" Condition=\"'\$(LinkerFlavor)' != '' and \$(CppLinker.Contains('clang'))\" />#" "${UNIX_TARGETS}"
sed -i "s#<LinkerArg Include=\"-Wl,--eh-frame-hdr\" Condition=\"'\\\$(_IsApplePlatform)' != 'true'\" />#<LinkerArg Include=\"-Wl,--eh-frame-hdr\" Condition=\"'\\\$(_IsApplePlatform)' != 'true' and '\\\$(_targetArchitecture)' != 'mips'\" />#" "${UNIX_TARGETS}"
sed -i "/<LinkerArg Include=\"-Wl,--eh-frame-hdr\"/a\\    <LinkerArg Include=\"-Wl,--no-eh-frame-hdr\" Condition=\"'\\\$(_targetArchitecture)' == 'mips'\" />" "${UNIX_TARGETS}"

ILC_TARGETS_PATH="${PATCH_DIR}/build/Microsoft.DotNet.ILCompiler.SingleEntry.targets"

echo "[3/4] run publish"
MIPS_BACKEND_FALLBACK="${DOTNET_MIPS_USE_ARM_BACKEND_FOR_EXPERIMENT:-0}"
MIPS_STUB_CODEGEN="${DOTNET_MIPS_STUB_CODEGEN:-0}"
if [[ "${MIPS_BACKEND_FALLBACK}" == "1" ]]; then
  echo "INFO: DOTNET_MIPS_USE_ARM_BACKEND_FOR_EXPERIMENT=1 (temporary ARM backend fallback for MIPS diagnostics)"
else
  echo "INFO: DOTNET_MIPS_USE_ARM_BACKEND_FOR_EXPERIMENT=${MIPS_BACKEND_FALLBACK} (safe mode, no fake ARM->MIPS fallback)"
fi
echo "INFO: DOTNET_MIPS_STUB_CODEGEN=${MIPS_STUB_CODEGEN} (1 means global temporary stub method bodies)"

if [[ -f "${MIPS_JIT_LIB_FROM_EXPERIMENTAL_ALLJITS}" ]]; then
  if [[ ! -f "${MIPS_JIT_LIB}" || "${MIPS_JIT_LIB_FROM_EXPERIMENTAL_ALLJITS}" -nt "${MIPS_JIT_LIB}" || "${DOTNET_MIPS_FORCE_RESEED_JIT:-0}" == "1" ]]; then
    mkdir -p "${ILC_BIN_DIR}"
    cp -f "${MIPS_JIT_LIB_FROM_EXPERIMENTAL_ALLJITS}" "${MIPS_JIT_LIB}"
    echo "INFO: seeded ${MIPS_JIT_LIB} from experimental alljits output"
  fi
fi

if [[ -f "${MIPS_JIT_LIB}" ]] && is_stub_mips_backend_signature "${MIPS_JIT_LIB}" && [[ -f "${MIPS_JIT_LIB_FROM_EXPERIMENTAL_ALLJITS}" ]]; then
  cp -f "${MIPS_JIT_LIB_FROM_EXPERIMENTAL_ALLJITS}" "${MIPS_JIT_LIB}"
  echo "INFO: replaced stub ${MIPS_JIT_LIB} from experimental alljits output"
fi

if [[ ! -f "${MIPS_JIT_LIB}" && -f "${MIPS_JIT_LIB_FROM_EXPERIMENTAL_ALLJITS}" ]]; then
  mkdir -p "${ILC_BIN_DIR}"
  cp -f "${MIPS_JIT_LIB_FROM_EXPERIMENTAL_ALLJITS}" "${MIPS_JIT_LIB}"
  echo "INFO: seeded ${MIPS_JIT_LIB} from experimental alljits output"
elif [[ ! -f "${MIPS_JIT_LIB}" && -f "${MIPS_JIT_LIB_FROM_ALLJITS}" ]]; then
  mkdir -p "${ILC_BIN_DIR}"
  cp -f "${MIPS_JIT_LIB_FROM_ALLJITS}" "${MIPS_JIT_LIB}"
  echo "INFO: seeded ${MIPS_JIT_LIB} from alljits output"
fi

if [[ ! -f "${MIPS_JIT_LIB}" ]]; then
  if [[ "${MIPS_BACKEND_FALLBACK}" == "1" ]]; then
    if [[ -f "${ARM_JIT_LIB_IN_ILC}" ]]; then
      cp -f "${ARM_JIT_LIB_IN_ILC}" "${MIPS_JIT_LIB}"
      echo "WARN: no MIPS JIT backend library found; copied ARM32 backend as temporary diagnostic fallback"
    elif [[ -f "${ARM_JIT_LIB_IN_HOSTPKG}" ]]; then
      cp -f "${ARM_JIT_LIB_IN_HOSTPKG}" "${MIPS_JIT_LIB}"
      echo "WARN: no MIPS JIT backend library found; copied ARM32 backend from host package as temporary diagnostic fallback"
    else
      echo "ERROR: missing both ${MIPS_JIT_LIB} and ARM fallback JIT library" >&2
      exit 1
    fi
  else
    echo "ERROR: missing MIPS JIT backend library: ${MIPS_JIT_LIB}" >&2
    echo "Hint: set DOTNET_MIPS_USE_ARM_BACKEND_FOR_EXPERIMENT=1 only for diagnostics." >&2
    exit 1
  fi
fi

if [[ "${MIPS_BACKEND_FALLBACK}" == "1" && "${DOTNET_MIPS_FORCE_ARM_BACKEND_COPY:-0}" == "1" ]]; then
  if [[ -f "${ARM_JIT_LIB_IN_ILC}" ]]; then
    cp -f "${ARM_JIT_LIB_IN_ILC}" "${MIPS_JIT_LIB}"
    echo "WARN: forced ARM fallback copy into ${MIPS_JIT_LIB} (diagnostics only)"
  elif [[ -f "${ARM_JIT_LIB_IN_HOSTPKG}" ]]; then
    cp -f "${ARM_JIT_LIB_IN_HOSTPKG}" "${MIPS_JIT_LIB}"
    echo "WARN: forced ARM fallback copy from host package (diagnostics only)"
  else
    echo "ERROR: forced ARM fallback requested but ARM JIT library is unavailable" >&2
    exit 1
  fi
fi

if is_arm_backend_signature "${MIPS_JIT_LIB}"; then
  if [[ "${MIPS_BACKEND_FALLBACK}" == "1" ]]; then
    echo "INFO: ${MIPS_JIT_LIB} is ARM32 backend in disguise (diagnostics mode)."
  else
    echo "ERROR: ${MIPS_JIT_LIB} still contains ARM32 backend signature; real MIPS codegen backend is not present." >&2
    echo "Hint: keep DOTNET_MIPS_USE_ARM_BACKEND_FOR_EXPERIMENT=0 to avoid producing fake-MIPS binaries." >&2
    exit 1
  fi
fi

set +e
DOTNET_MIPS_USE_ARM_BACKEND_FOR_EXPERIMENT="${MIPS_BACKEND_FALLBACK}" \
DOTNET_MIPS_STUB_CODEGEN="${MIPS_STUB_CODEGEN}" \
"${DOTNET}" publish "${PROJECT_FILE}" \
  -c Release \
  -r linux-mips \
  -o "${PUBLISH_DIR}" \
  -p:PublishAot=true \
  -p:Optimize=false \
  -p:InvariantGlobalization=true \
  -p:NuGetAudit=false \
  -p:RestoreIgnoreFailedSources=true \
  -p:TreatWarningsAsErrors=false \
  -p:WarningsAsErrors= \
  -p:NoWarn=NU1900 \
  -p:PositionIndependentExecutable=false \
  -p:PublishAotUsingRuntimePack=false \
  -p:IlcHostPackagePath="${HOST_ILC}" \
  -p:RuntimePackagePath="${OVERRIDE_PACK}" \
  -p:IlcToolsPath="${ILC_BIN_DIR}/" \
  -p:IlcFrameworkPath="${OVERRIDE_PACK}/runtimes/linux-mips/lib/" \
  -p:IlcFrameworkNativePath="${NATIVE_DST}/" \
  -p:IlcSdkPath="${NATIVE_DST}/" \
  -p:CppCompilerAndLinker=/usr/bin/mips-linux-gnu-gcc \
  -p:ILCompilerTargetsPath="${ILC_TARGETS_PATH}" \
  -p:_IlcReferencedAsPackage=false \
  -p:IlcDehydrate=false \
  -p:StripSymbols=false \
  ${EXTRA_PUBLISH_ARGS} \
  >"${LOG_FILE}" 2>&1
RC=$?
set -e

echo "[4/4] summary"
if [[ ${RC} -eq 0 ]]; then
  BIN="${PUBLISH_DIR}/$(basename "${PROJECT_FILE%.csproj}")"
  if [[ ! -f "${BIN}" ]]; then
    echo "Publish success but executable not found: ${BIN}" >&2
    ls -lh "${PUBLISH_DIR}" || true
    exit 1
  fi

  if [[ "${DOTNET_MIPS_DISABLE_BINARY_PATCH:-0}" != "1" ]]; then
    patch_rhyield_transition_slot_overlap "${BIN}"
    if [[ "${DOTNET_MIPS_PATCH_RUNTIMEIMPORTS_RA_SLOT:-1}" == "1" ]]; then
      patch_runtimeimports_ra_slot_overlap "${BIN}"
    fi
    if [[ "${DOTNET_MIPS_PATCH_NATIVEFORMAT_GUARDS:-1}" == "1" ]]; then
      patch_nativeformat_badimage_guards "${BIN}"
    fi
    if [[ "${DOTNET_MIPS_PATCH_PINVOKE_MODULE_FIXUP:-1}" == "1" ]]; then
      patch_fixupmodulecell_default_handle "${BIN}"
    fi
  else
    echo "INFO: DOTNET_MIPS_DISABLE_BINARY_PATCH=1, skip post-link binary patch."
  fi

  if command -v readelf >/dev/null 2>&1; then
    MANAGED_MAIN_SIZE="$(
      readelf -s "${BIN}" 2>/dev/null \
        | awk '$8=="__managed__Main"{print $3; exit}'
    )"
    if [[ -n "${MANAGED_MAIN_SIZE}" && "${MANAGED_MAIN_SIZE}" == "0" ]]; then
      echo "Publish produced ${BIN}, but __managed__Main size is 0." >&2
      echo "This indicates MIPS backend still emitted empty method bodies (not runnable yet)." >&2
      exit 2
    fi
  fi

  echo "Publish success: ${PUBLISH_DIR}"
  ls -lh "${PUBLISH_DIR}"
  exit 0
fi

echo "Publish failed, tail log:"
tail -n 120 "${LOG_FILE}" || true
echo "LOG=${LOG_FILE}"
exit ${RC}
