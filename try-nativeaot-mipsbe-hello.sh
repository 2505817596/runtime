#!/usr/bin/env bash
set -euo pipefail

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
DOTNET="${DOTNET:-${REPO_ROOT}/.dotnet/dotnet}"
WORK_DIR="${WORK_DIR:-${REPO_ROOT}/artifacts/mipsbe-dotnet-hello}"
PROJECT_DIR="${WORK_DIR}/src"
PUBLISH_DIR="${WORK_DIR}/publish"
LOG_FILE="${WORK_DIR}/publish.log"
RID="${RID:-linux-mips}"
EXTRA_PUBLISH_ARGS="${EXTRA_PUBLISH_ARGS:-}"
SDK_VERSION="${SDK_VERSION:-11.0.0-alpha.1.26060.102}"
ENABLE_MIPS_SDK_OVERLAY="${ENABLE_MIPS_SDK_OVERLAY:-true}"

mkdir -p "${PROJECT_DIR}" "${PUBLISH_DIR}"

cat > "${PROJECT_DIR}/HelloMips.csproj" <<EOF
<Project Sdk="Microsoft.NET.Sdk">
  <PropertyGroup>
    <OutputType>Exe</OutputType>
    <TargetFramework>net11.0</TargetFramework>
    <ImplicitUsings>enable</ImplicitUsings>
    <Nullable>enable</Nullable>
  </PropertyGroup>
$(if [[ "${ENABLE_MIPS_SDK_OVERLAY}" == "true" ]]; then cat <<'XML'
  <ItemGroup>
    <KnownILCompilerPack Update="@(KnownILCompilerPack->WithMetadataValue('Identity', 'Microsoft.DotNet.ILCompiler')->WithMetadataValue('TargetFramework', 'net11.0'))"
                         ILCompilerRuntimeIdentifiers="%(ILCompilerRuntimeIdentifiers);linux-mips" />
    <KnownRuntimePack Update="@(KnownRuntimePack->WithMetadataValue('Identity', 'Microsoft.NETCore.App')->WithMetadataValue('RuntimePackLabels', 'NativeAOT')->WithMetadataValue('TargetFramework', 'net11.0'))"
                      RuntimePackRuntimeIdentifiers="%(RuntimePackRuntimeIdentifiers);linux-mips" />
    <KnownFrameworkReference Update="@(KnownFrameworkReference->WithMetadataValue('Identity', 'Microsoft.NETCore.App')->WithMetadataValue('TargetFramework', 'net11.0'))"
                             RuntimePackRuntimeIdentifiers="%(RuntimePackRuntimeIdentifiers);linux-mips" />
  </ItemGroup>
XML
fi | sed "s/SDK_VERSION_PLACEHOLDER/${SDK_VERSION}/g")
</Project>
EOF

cat > "${PROJECT_DIR}/Program.cs" <<'EOF'
Console.WriteLine("Hello from .NET NativeAOT MIPS (attempt)");
EOF

echo "Trying NativeAOT publish for RID=${RID}"
set +e
"${DOTNET}" publish "${PROJECT_DIR}/HelloMips.csproj" -c Release -r "${RID}" \
  -p:PublishAot=true \
  -p:InvariantGlobalization=true \
  -p:IlcOptimizationPreference=Speed \
  ${EXTRA_PUBLISH_ARGS} \
  -o "${PUBLISH_DIR}" \
  > "${LOG_FILE}" 2>&1
RC=$?
set -e

if [[ ${RC} -ne 0 ]]; then
  echo "Publish failed (expected at current stage)."
  echo "---- last 80 lines of publish.log ----"
  tail -n 80 "${LOG_FILE}" || true
  echo "LOG=${LOG_FILE}"
  exit ${RC}
fi

echo "Publish succeeded."
echo "PUBLISH_DIR=${PUBLISH_DIR}"
