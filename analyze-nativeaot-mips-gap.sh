#!/usr/bin/env bash
set -euo pipefail

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
MONO_ROOT="${MONO_ROOT:-/home/mono}"
OUT_DIR="${OUT_DIR:-${REPO_ROOT}/artifacts/log}"
STAMP="$(date +%Y%m%d-%H%M%S)"
OUT_FILE="${OUT_FILE:-${OUT_DIR}/nativeaot-mips-gap-${STAMP}.report.txt}"

mkdir -p "${OUT_DIR}"

if ! command -v rg >/dev/null 2>&1; then
  echo "ERROR: ripgrep (rg) is required." >&2
  exit 1
fi

if [[ ! -d "${REPO_ROOT}/src/coreclr/nativeaot" ]]; then
  echo "ERROR: invalid runtime root: ${REPO_ROOT}" >&2
  exit 1
fi

section() {
  local title="$1"
  printf '\n==== %s ====\n' "${title}"
}

{
  section "Inputs"
  printf 'RUNTIME_ROOT=%s\n' "${REPO_ROOT}"
  printf 'MONO_ROOT=%s\n' "${MONO_ROOT}"
  printf 'DATE=%s\n' "$(date -Iseconds)"

  section "NativeAOT arch gates"
  rg -n --no-heading "Platforms>|ValidArchitectures|_NativeAotSupportedArch|TargetArchitecture" \
    "${REPO_ROOT}/src/coreclr/nativeaot/Directory.Build.props" \
    "${REPO_ROOT}/src/coreclr/tools/aot/ILCompiler/ILCompilerRootCommand.cs" \
    "${REPO_ROOT}/src/coreclr/tools/aot/crossgen2/Crossgen2RootCommand.cs" \
    "${REPO_ROOT}/eng/Subsets.props" || true

  section "RID graph mips entries"
  rg -n --no-heading "mips" \
    "${REPO_ROOT}/src/libraries/Microsoft.NETCore.Platforms/src/PortableRuntimeIdentifierGraph.json" \
    "${REPO_ROOT}/src/libraries/Microsoft.NETCore.Platforms/src/runtime.json" || true

  section "NativeAOT files mentioning riscv/loongarch but not mips"
  mapfile -t candidate_files < <(
    rg -l "(loongarch64|riscv64|TARGET_LOONGARCH64|TARGET_RISCV64)" \
      "${REPO_ROOT}/src/coreclr/nativeaot" \
      "${REPO_ROOT}/src/coreclr/tools" 2>/dev/null || true
  )
  for file in "${candidate_files[@]}"; do
    if ! rg -q "(mips|MIPS|TARGET_MIPS)" "${file}"; then
      printf '%s\n' "${file}"
    fi
  done

  section "MIPS in coreclr/nativeaot/tools"
  rg -n --no-heading "(mips|MIPS|TARGET_MIPS)" \
    "${REPO_ROOT}/src/coreclr/nativeaot" \
    "${REPO_ROOT}/src/coreclr/tools" || true

  section "Mono MIPS reference files"
  if [[ -d "${MONO_ROOT}" ]]; then
    find "${MONO_ROOT}/mono" -type f \
      \( -name '*mips*' -o -path '*/arch/mips/*' \) \
      | sort
  else
    echo "WARN: MONO_ROOT not found: ${MONO_ROOT}"
  fi

  section "Mono mini mips hotspots"
  if [[ -f "${MONO_ROOT}/mono/mini/Makefile.am.in" ]]; then
    rg -n --no-heading "mips" "${MONO_ROOT}/mono/mini/Makefile.am.in" || true
  fi
  for f in \
    "${MONO_ROOT}/mono/mini/mini-mips.h" \
    "${MONO_ROOT}/mono/mini/mini-mips.c" \
    "${MONO_ROOT}/mono/mini/exceptions-mips.c" \
    "${MONO_ROOT}/mono/mini/tramp-mips.c" \
    "${MONO_ROOT}/mono/mini/cpu-mips.md"; do
    [[ -f "${f}" ]] && printf '%s\n' "${f}"
  done

  section "Suggested first-touch files"
  cat <<'EOF'
src/coreclr/tools/Common/TypeSystem/Common/TargetArchitecture.cs
src/coreclr/tools/Common/TypeSystem/Common/TargetDetails.cs
src/coreclr/tools/Common/CommandLineHelpers.cs
src/coreclr/tools/aot/ILCompiler/ILCompilerRootCommand.cs
src/coreclr/nativeaot/Directory.Build.props
eng/Subsets.props
src/coreclr/nativeaot/Runtime/unix/NativeContext.h
src/coreclr/nativeaot/Runtime/unix/NativeContext.cpp
src/coreclr/nativeaot/Runtime/regdisplay.h
src/coreclr/nativeaot/Common/src/Internal/Runtime/TransitionBlock.cs
EOF

  section "Latest NativeAOT publish blocker"
  LATEST_PUBLISH_LOG="${REPO_ROOT}/artifacts/mipsbe-dotnet-hello/publish.log"
  if [[ -f "${LATEST_PUBLISH_LOG}" ]]; then
    tail -n 120 "${LATEST_PUBLISH_LOG}" || true
  else
    echo "WARN: publish log not found: ${LATEST_PUBLISH_LOG}"
  fi

  section "ELF sanity check (generated object vs runtime archive)"
  GEN_OBJ="${REPO_ROOT}/artifacts/obj/HelloMips/Release/net11.0/linux-mips/native/HelloMips.o"
  RUNTIME_ARCHIVE="/root/.nuget/packages/microsoft.netcore.app.runtime.nativeaot.linux-mips/11.0.0-alpha.1.26060.102/runtimes/linux-mips/native/libSystem.Native.a"
  if command -v readelf >/dev/null 2>&1 && [[ -f "${GEN_OBJ}" ]]; then
    echo "[HelloMips.o]"
    readelf -h "${GEN_OBJ}" | sed -n '1,25p' || true
  else
    echo "WARN: readelf missing or object missing"
  fi
  if command -v readelf >/dev/null 2>&1 && [[ -f "${RUNTIME_ARCHIVE}" ]]; then
    echo
    echo "[libSystem.Native.a first member]"
    FIRST_MEMBER="$(ar t "${RUNTIME_ARCHIVE}" | head -n 1 || true)"
    echo "member=${FIRST_MEMBER}"
    if [[ -n "${FIRST_MEMBER}" ]]; then
      TMP_MEMBER="/tmp/nativeaot-mips-first-member.o"
      ar p "${RUNTIME_ARCHIVE}" "${FIRST_MEMBER}" > "${TMP_MEMBER}" || true
      if [[ -s "${TMP_MEMBER}" ]]; then
        readelf -h "${TMP_MEMBER}" | sed -n '1,25p' || true
      fi
    fi
  else
    echo "WARN: readelf missing or runtime archive missing"
  fi

  section "Current mips-specific local changes (git diff --name-only)"
  (cd "${REPO_ROOT}" && git diff --name-only | rg -n "mips|MIPS|ILCompiler|JitConfigProvider|CorInfoImpl|AssemblyStubNode|ILLink|targetingpacks|runtime.json|PortableRuntimeIdentifierGraph|build-rootfs|toolchain|Subsets" || true)
} > "${OUT_FILE}"

printf 'Report written: %s\n' "${OUT_FILE}"
