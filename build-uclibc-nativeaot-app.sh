#!/usr/bin/env bash
set -euo pipefail

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"

TOOLCHAIN_ROOT="${TOOLCHAIN_ROOT:-/home/luckfox-pico/tools/linux/toolchain/arm-rockchip830-linux-uclibcgnueabihf}"
TOOLCHAIN_BIN="${TOOLCHAIN_ROOT}/bin"
CROSS_TRIPLE="${CROSS_TRIPLE:-arm-rockchip830-linux-uclibcgnueabihf}"

TARGET_RID="${TARGET_RID:-linux-uclibc-arm}"
NATIVEAOT_PACK_RID="${NATIVEAOT_PACK_RID:-linux-arm}"
CONFIG="${CONFIG:-Release}"

DOTNET_HOST="${DOTNET_HOST:-${REPO_ROOT}/.dotnet/dotnet}"
DOTNET_CLI_HOME="${DOTNET_CLI_HOME:-${REPO_ROOT}/.dotnet_cli_home}"
NUGET_PACKAGES="${NUGET_PACKAGES:-/root/.nuget/packages}"
STRIP_SYMBOLS="${STRIP_SYMBOLS:-false}"
INVARIANT_GLOBALIZATION="${INVARIANT_GLOBALIZATION:-true}"
PATCH_ROOT="${PATCH_ROOT:-/tmp/uclibc-nativeaot-work}"

usage() {
  cat <<'USAGE'
Usage:
  ./build-uclibc-nativeaot-app.sh <project.csproj|project_dir> [output_dir]

Environment overrides:
  TOOLCHAIN_ROOT=/home/luckfox-pico/tools/linux/toolchain/arm-rockchip830-linux-uclibcgnueabihf
  CROSS_TRIPLE=arm-rockchip830-linux-uclibcgnueabihf
  TARGET_RID=linux-uclibc-arm
  NATIVEAOT_PACK_RID=linux-arm
  CONFIG=Release
  DOTNET_HOST=/home/runtime/.dotnet/dotnet
  NUGET_PACKAGES=/root/.nuget/packages
  ILC_VERSION=11.0.0-alpha.1.26060.102
  ILLINK_VERSION=11.0.0-alpha.1.26060.102
  STRIP_SYMBOLS=false
  INVARIANT_GLOBALIZATION=true
USAGE
}

pick_latest_version() {
  local dir="$1"
  if [[ ! -d "$dir" ]]; then
    return 1
  fi
  local latest
  latest="$(ls -1 "$dir" | sort -V | tail -n1)"
  [[ -n "$latest" ]] || return 1
  printf '%s\n' "$latest"
}

resolve_project() {
  local input="$1"
  if [[ -f "$input" && "$input" == *.csproj ]]; then
    realpath "$input"
    return 0
  fi

  if [[ -d "$input" ]]; then
    local found
    found="$(find "$input" -maxdepth 1 -type f -name '*.csproj' | head -n1 || true)"
    if [[ -n "$found" ]]; then
      realpath "$found"
      return 0
    fi
  fi

  return 1
}

require_exec() {
  [[ -x "$1" ]] || { echo "ERROR: executable not found: $1" >&2; exit 1; }
}

require_dir() {
  [[ -d "$1" ]] || { echo "ERROR: directory not found: $1" >&2; exit 1; }
}

require_file() {
  [[ -f "$1" ]] || { echo "ERROR: file not found: $1" >&2; exit 1; }
}

prepare_patches() {
  local ilc_pkg_root="$1"
  local illink_pkg_root="$2"
  local cc_path="$3"
  local ar_path="$4"

  rm -rf "$PATCH_ROOT"
  mkdir -p "$PATCH_ROOT"

  cp -a "$ilc_pkg_root/build" "$PATCH_ROOT/build"
  mkdir -p "$PATCH_ROOT/tools"
  ln -s "$ilc_pkg_root/tools/netstandard" "$PATCH_ROOT/tools/netstandard"

  cp "$illink_pkg_root/build/Microsoft.NET.ILLink.targets" "$PATCH_ROOT/Microsoft.NET.ILLink.inproc.targets"
  sed -i 's/ TaskFactory="TaskHostFactory"//g' "$PATCH_ROOT/Microsoft.NET.ILLink.inproc.targets"

  local unix_targets="$PATCH_ROOT/build/Microsoft.NETCore.Native.Unix.targets"

  sed -i "s#<LinkerArg Include=\"--target=\$(TargetTriple)\" Condition=\"'\$(TargetTriple)' != ''\" />#<LinkerArg Include=\"--target=\$(TargetTriple)\" Condition=\"'\$(TargetTriple)' != '' and \$(CppLinker.Contains('clang'))\" />#" "$unix_targets"

  if ! rg -n "UclibcCompatLibrary" "$unix_targets" >/dev/null 2>&1; then
    sed -i "/-Wl,--eh-frame-hdr/a\\      <LinkerArg Include=\"\$(UclibcCompatLibrary)\" Condition=\"'\$(UclibcCompatLibrary)' != '' and Exists('\$(UclibcCompatLibrary)')\" />" "$unix_targets"
  fi

  mkdir -p "$PATCH_ROOT/uclibc-compat"
  cat > "$PATCH_ROOT/uclibc-compat/uclibc_compat_time64.c" <<'CFILE'
#define _GNU_SOURCE
#define _LARGEFILE64_SOURCE
#include <time.h>
#include <sys/stat.h>
#include <sys/resource.h>
#include <sys/time.h>
#include <fcntl.h>
#include <errno.h>
#include <sys/ioctl.h>
#include <sys/prctl.h>
#include <sys/socket.h>
#include <sys/uio.h>
#include <pthread.h>
#include <stdio.h>
#include <stdarg.h>
#include <unistd.h>
#include <string.h>
#include <stdint.h>
#include <stdlib.h>

typedef struct {
  int64_t tv_sec;
  long tv_nsec;
} timespec64_compat;

typedef struct {
  int64_t tv_sec;
  int64_t tv_usec;
} timeval64_compat;

int __clock_gettime64(clockid_t clk_id, timespec64_compat* tp)
{
  struct timespec ts;
  int rc = clock_gettime(clk_id, &ts);
  if (rc == 0 && tp) {
    tp->tv_sec = (int64_t)ts.tv_sec;
    tp->tv_nsec = ts.tv_nsec;
  }
  return rc;
}

int __clock_nanosleep_time64(clockid_t clock_id, int flags, const timespec64_compat* req, timespec64_compat* rem)
{
  if (!req) return -1;

  struct timespec req32;
  struct timespec rem32;
  struct timespec* prem32 = rem ? &rem32 : NULL;

  req32.tv_sec = (time_t)req->tv_sec;
  req32.tv_nsec = req->tv_nsec;

#ifdef _POSIX_CLOCK_SELECTION
  int rc = clock_nanosleep(clock_id, flags, &req32, prem32);
#else
  (void)clock_id;
  (void)flags;
  int rc = nanosleep(&req32, prem32);
  if (rc != 0) {
    if (rem && prem32) {
      rem->tv_sec = (int64_t)rem32.tv_sec;
      rem->tv_nsec = rem32.tv_nsec;
    }
    return errno;
  }
#endif

  if (rc == 0 && rem) {
    rem->tv_sec = (int64_t)rem32.tv_sec;
    rem->tv_nsec = rem32.tv_nsec;
  }

  return rc;
}

int __nanosleep64(const timespec64_compat* req, timespec64_compat* rem)
{
  if (!req) return -1;

  struct timespec req32;
  struct timespec rem32;
  struct timespec* prem32 = rem ? &rem32 : NULL;

  req32.tv_sec = (time_t)req->tv_sec;
  req32.tv_nsec = req->tv_nsec;

  int rc = nanosleep(&req32, prem32);
  if (rc == 0 && rem) {
    rem->tv_sec = (int64_t)rem32.tv_sec;
    rem->tv_nsec = rem32.tv_nsec;
  }
  return rc;
}

int __pthread_cond_timedwait64(pthread_cond_t* cond, pthread_mutex_t* mutex, const timespec64_compat* abstime)
{
  if (!abstime) return pthread_cond_wait(cond, mutex);
  struct timespec ts32;
  ts32.tv_sec = (time_t)abstime->tv_sec;
  ts32.tv_nsec = abstime->tv_nsec;
  return pthread_cond_timedwait(cond, mutex, &ts32);
}

int __stat64_time64(const char* path, struct stat* st) { return stat(path, st); }
int __lstat64_time64(const char* path, struct stat* st) { return lstat(path, st); }
int __fstat64_time64(int fd, struct stat* st) { return fstat(fd, st); }

static int fcntl_cmd_needs_arg(int cmd)
{
  switch (cmd) {
#ifdef F_GETFD
    case F_GETFD:
#endif
#ifdef F_GETFL
    case F_GETFL:
#endif
#ifdef F_GETOWN
    case F_GETOWN:
#endif
#ifdef F_GETSIG
    case F_GETSIG:
#endif
#ifdef F_GETLEASE
    case F_GETLEASE:
#endif
#ifdef F_GETPIPE_SZ
    case F_GETPIPE_SZ:
#endif
      return 0;
    default:
      return 1;
  }
}

int __fcntl_time64(int fd, int cmd, ...)
{
  if (!fcntl_cmd_needs_arg(cmd)) {
    return fcntl(fd, cmd);
  }

  va_list ap;
  unsigned long arg;
  va_start(ap, cmd);
  arg = va_arg(ap, unsigned long);
  va_end(ap);
  return fcntl(fd, cmd, arg);
}

int __ioctl_time64(int fd, unsigned long request, ...)
{
  va_list ap;
  void* arg;
  va_start(ap, request);
  arg = va_arg(ap, void*);
  va_end(ap);
  return ioctl(fd, request, arg);
}

time_t __time64(time_t* t) { return time(t); }

ssize_t __getdelim(char** lineptr, size_t* n, int delim, FILE* stream) { return getdelim(lineptr, n, delim, stream); }

int __isoc99_sscanf(const char* str, const char* format, ...)
{
  va_list ap;
  int result;
  va_start(ap, format);
  result = vsscanf(str, format, ap);
  va_end(ap);
  return result;
}

int __prctl_time64(int option, ...)
{
  va_list ap;
  unsigned long arg2, arg3, arg4, arg5;
  va_start(ap, option);
  arg2 = va_arg(ap, unsigned long);
  arg3 = va_arg(ap, unsigned long);
  arg4 = va_arg(ap, unsigned long);
  arg5 = va_arg(ap, unsigned long);
  va_end(ap);
  return prctl(option, arg2, arg3, arg4, arg5);
}

long __sysconf(int name) { return sysconf(name); }

int __getsockopt64(int fd, int level, int optname, void* optval, socklen_t* optlen)
{
  return getsockopt(fd, level, optname, optval, optlen);
}

int __setsockopt64(int fd, int level, int optname, const void* optval, socklen_t optlen)
{
  return setsockopt(fd, level, optname, optval, optlen);
}

ssize_t __recvmsg64(int fd, struct msghdr* msg, int flags) { return recvmsg(fd, msg, flags); }
ssize_t __sendmsg64(int fd, const struct msghdr* msg, int flags) { return sendmsg(fd, msg, flags); }

ssize_t preadv64(int fd, const struct iovec* iov, int iovcnt, int64_t offset)
{
#if defined(__GLIBC__)
  return preadv(fd, iov, iovcnt, (off_t)offset);
#else
  ssize_t total = 0;
  int64_t off = offset;
  for (int i = 0; i < iovcnt; i++) {
    ssize_t r = pread(fd, iov[i].iov_base, iov[i].iov_len, (off_t)off);
    if (r < 0) return (total > 0) ? total : -1;
    total += r;
    off += r;
    if ((size_t)r < iov[i].iov_len) break;
  }
  return total;
#endif
}

ssize_t pwritev64(int fd, const struct iovec* iov, int iovcnt, int64_t offset)
{
#if defined(__GLIBC__)
  return pwritev(fd, iov, iovcnt, (off_t)offset);
#else
  ssize_t total = 0;
  int64_t off = offset;
  for (int i = 0; i < iovcnt; i++) {
    ssize_t r = pwrite(fd, iov[i].iov_base, iov[i].iov_len, (off_t)off);
    if (r < 0) return (total > 0) ? total : -1;
    total += r;
    off += r;
    if ((size_t)r < iov[i].iov_len) break;
  }
  return total;
#endif
}

int __gettimeofday64(timeval64_compat* tv, void* tz)
{
  struct timeval tv32;
  int rc = gettimeofday(&tv32, (struct timezone*)tz);
  if (rc == 0 && tv) {
    tv->tv_sec = (int64_t)tv32.tv_sec;
    tv->tv_usec = (int64_t)tv32.tv_usec;
  }
  return rc;
}

int __getrusage64(int who, struct rusage* usage) { return getrusage(who, usage); }

struct tm* __gmtime64(const int64_t* timer)
{
  static __thread struct tm tm_tls;
  if (!timer) {
    errno = EINVAL;
    return NULL;
  }

  time_t t = (time_t)(*timer);
  if (gmtime_r(&t, &tm_tls) == NULL) {
    return NULL;
  }

  return &tm_tls;
}

int64_t __mktime64(struct tm* tmv) { return (int64_t)mktime(tmv); }

int64_t __timegm64(struct tm* tmv)
{
  extern time_t timegm(struct tm*) __attribute__((weak));
  if (timegm) {
    return (int64_t)timegm(tmv);
  }

  char* oldtz = getenv("TZ");
  char oldbuf[128];
  if (oldtz) {
    strncpy(oldbuf, oldtz, sizeof(oldbuf) - 1);
    oldbuf[sizeof(oldbuf) - 1] = '\0';
  }
  setenv("TZ", "UTC0", 1);
  tzset();
  time_t t = mktime(tmv);
  if (oldtz) setenv("TZ", oldbuf, 1); else unsetenv("TZ");
  tzset();
  return (int64_t)t;
}

unsigned long getauxval(unsigned long type)
{
  (void)type;
  return 0;
}
CFILE

  "$cc_path" -c -O2 -fPIC "$PATCH_ROOT/uclibc-compat/uclibc_compat_time64.c" -o "$PATCH_ROOT/uclibc-compat/uclibc_compat_time64.o"
  "$ar_path" rcs "$PATCH_ROOT/uclibc-compat/libuclibc_compat_time64.a" "$PATCH_ROOT/uclibc-compat/uclibc_compat_time64.o"
}

build_sigaction_preload_fix() {
  local cc_path="$1"
  local out_dir="$2"

  cat > "$PATCH_ROOT/uclibc-compat/sigaction_preload_fix.c" <<'CFILE'
#define _GNU_SOURCE
#include <signal.h>
#include <dlfcn.h>
#include <errno.h>

typedef int (*sigaction_fn_t)(int, const struct sigaction*, struct sigaction*);

int sigaction(int signum, const struct sigaction* act, struct sigaction* oldact)
{
    static sigaction_fn_t real_sigaction = 0;
    if (real_sigaction == 0)
    {
        real_sigaction = (sigaction_fn_t)dlsym(RTLD_NEXT, "sigaction");
        if (real_sigaction == 0)
        {
            errno = ENOSYS;
            return -1;
        }
    }

    struct sigaction patched;
    const struct sigaction* call_act = act;

    if (act != 0)
    {
        patched = *act;
        if ((patched.sa_flags & SA_SIGINFO) == 0 && patched.sa_sigaction != 0)
        {
            patched.sa_flags |= SA_SIGINFO;
        }
        call_act = &patched;
    }

    int rc = real_sigaction(signum, call_act, oldact);

    if (rc == 0 && oldact != 0)
    {
        if (oldact->sa_handler == SIG_DFL || oldact->sa_handler == SIG_IGN)
        {
            oldact->sa_flags &= ~SA_SIGINFO;
        }
    }

    return rc;
}
CFILE

  "$cc_path" -shared -fPIC -O2 "$PATCH_ROOT/uclibc-compat/sigaction_preload_fix.c" -o "$out_dir/libsigaction_fix.so"
}

PROJECT_INPUT="${1:-}"
if [[ -z "$PROJECT_INPUT" ]]; then
  usage
  exit 1
fi

PROJECT_FILE="$(resolve_project "$PROJECT_INPUT" || true)"
if [[ -z "$PROJECT_FILE" ]]; then
  echo "ERROR: cannot resolve csproj from: $PROJECT_INPUT" >&2
  usage
  exit 1
fi

APP_NAME="$(basename "${PROJECT_FILE%.csproj}")"
OUT_DIR="${2:-${REPO_ROOT}/artifacts/uclibc-nativeaot/${APP_NAME}}"

if [[ ! -x "$DOTNET_HOST" ]]; then
  if command -v dotnet >/dev/null 2>&1; then
    DOTNET_HOST="$(command -v dotnet)"
  else
    echo "ERROR: dotnet not found. Set DOTNET_HOST first." >&2
    exit 1
  fi
fi

CC_PATH="${TOOLCHAIN_BIN}/${CROSS_TRIPLE}-gcc"
if [[ ! -x "$CC_PATH" ]]; then
  DETECTED_GCC="$(find "${TOOLCHAIN_BIN}" -maxdepth 1 -type f -name '*-gcc' | head -n1 || true)"
  if [[ -n "$DETECTED_GCC" ]]; then
    CC_PATH="$DETECTED_GCC"
    CROSS_TRIPLE="$(basename "$DETECTED_GCC" -gcc)"
  fi
fi

AR_PATH="${TOOLCHAIN_BIN}/${CROSS_TRIPLE}-ar"
require_exec "$CC_PATH"
require_exec "$AR_PATH"
require_dir "$NUGET_PACKAGES"

ILC_VERSION="${ILC_VERSION:-$(pick_latest_version "${NUGET_PACKAGES}/microsoft.dotnet.ilcompiler")}" 
ILLINK_VERSION="${ILLINK_VERSION:-$(pick_latest_version "${NUGET_PACKAGES}/microsoft.net.illink.tasks")}" 

[[ -n "$ILC_VERSION" ]] || { echo "ERROR: cannot detect ILC_VERSION" >&2; exit 1; }
[[ -n "$ILLINK_VERSION" ]] || { echo "ERROR: cannot detect ILLINK_VERSION" >&2; exit 1; }

ILC_PACKAGE_ROOT="${ILC_PACKAGE_ROOT:-${NUGET_PACKAGES}/microsoft.dotnet.ilcompiler/${ILC_VERSION}}"
ILLINK_PACKAGE_ROOT="${ILLINK_PACKAGE_ROOT:-${NUGET_PACKAGES}/microsoft.net.illink.tasks/${ILLINK_VERSION}}"
HOST_ILC_PACKAGE="${HOST_ILC_PACKAGE:-${NUGET_PACKAGES}/runtime.linux-x64.microsoft.dotnet.ilcompiler/${ILC_VERSION}}"
TARGET_NATIVEAOT_PACKAGE="${TARGET_NATIVEAOT_PACKAGE:-${NUGET_PACKAGES}/microsoft.netcore.app.runtime.nativeaot.${NATIVEAOT_PACK_RID}/${ILC_VERSION}}"

require_dir "$ILC_PACKAGE_ROOT"
require_dir "$ILLINK_PACKAGE_ROOT"
require_dir "$HOST_ILC_PACKAGE"
require_dir "$TARGET_NATIVEAOT_PACKAGE"

RUNTIME_IDENTIFIER_GRAPH_PATH="${RUNTIME_IDENTIFIER_GRAPH_PATH:-${REPO_ROOT}/src/libraries/Microsoft.NETCore.Platforms/src/runtime.json}"
if [[ ! -f "$RUNTIME_IDENTIFIER_GRAPH_PATH" ]]; then
  SDK_BASE_PATH="$(${DOTNET_HOST} --info | awk '/Base Path/{print $3}')"
  RUNTIME_IDENTIFIER_GRAPH_PATH="${SDK_BASE_PATH%/}/RuntimeIdentifierGraph.json"
fi
require_file "$RUNTIME_IDENTIFIER_GRAPH_PATH"

mkdir -p "$DOTNET_CLI_HOME"
mkdir -p "$OUT_DIR"

prepare_patches "$ILC_PACKAGE_ROOT" "$ILLINK_PACKAGE_ROOT" "$CC_PATH" "$AR_PATH"

export PATH="$(dirname "$DOTNET_HOST"):${TOOLCHAIN_BIN}:${PATH}"
export DOTNET_CLI_HOME
export NUGET_PACKAGES

echo "PROJECT_FILE=${PROJECT_FILE}"
echo "OUT_DIR=${OUT_DIR}"
echo "TARGET_RID=${TARGET_RID}"
echo "NATIVEAOT_PACK_RID=${NATIVEAOT_PACK_RID}"
echo "ILC_VERSION=${ILC_VERSION}"
echo "ILLINK_VERSION=${ILLINK_VERSION}"
echo "CC_PATH=${CC_PATH}"

"${DOTNET_HOST}" publish "${PROJECT_FILE}" \
  -c "${CONFIG}" \
  -r "${TARGET_RID}" \
  -o "${OUT_DIR}" \
  -p:PublishAot=true \
  -p:SelfContained=true \
  -p:UseSharedCompilation=false \
  -p:InvariantGlobalization="${INVARIANT_GLOBALIZATION}" \
  -p:RuntimeIdentifierGraphPath="${RUNTIME_IDENTIFIER_GRAPH_PATH}" \
  -p:PublishAotUsingRuntimePack=false \
  -p:IlcHostPackagePath="${HOST_ILC_PACKAGE}" \
  -p:RuntimePackagePath="${TARGET_NATIVEAOT_PACKAGE}" \
  -p:IlcToolsPath="${HOST_ILC_PACKAGE}/tools/" \
  -p:IlcFrameworkPath="${TARGET_NATIVEAOT_PACKAGE}/runtimes/${NATIVEAOT_PACK_RID}/lib/" \
  -p:IlcFrameworkNativePath="${TARGET_NATIVEAOT_PACKAGE}/runtimes/${NATIVEAOT_PACK_RID}/native/" \
  -p:IlcSdkPath="${TARGET_NATIVEAOT_PACKAGE}/runtimes/${NATIVEAOT_PACK_RID}/native/" \
  -p:CppCompilerAndLinker="${CC_PATH}" \
  -p:TargetTriple= \
  -p:StripSymbols="${STRIP_SYMBOLS}" \
  -p:UclibcCompatLibrary="${PATCH_ROOT}/uclibc-compat/libuclibc_compat_time64.a" \
  -p:ILCompilerTargetsPath="${PATCH_ROOT}/build/Microsoft.DotNet.ILCompiler.SingleEntry.targets" \
  -p:ILLinkTargetsPath="${PATCH_ROOT}/Microsoft.NET.ILLink.inproc.targets" \
  -p:_IlcReferencedAsPackage=false \
  --ignore-failed-sources \
  -p:NuGetAudit=false \
  -v:m

build_sigaction_preload_fix "$CC_PATH" "$OUT_DIR"

echo
echo "Publish done: ${OUT_DIR}"
ls -lh "${OUT_DIR}"

if command -v file >/dev/null 2>&1; then
  echo
  file "${OUT_DIR}/${APP_NAME}" || true
fi
