# NativeAOT MIPS bring-up（基于 Mono 参考）

> 目标：在 `dotnet/runtime` 中推进 `NativeAOT` 对 `MIPS` 的可用支持。  
> 当前仓库状态：`NativeAOT` 仍未内建 `MIPS` 后端，这是一项端到端移植工作，不是单开关可完成。

## 1. 先定目标 ABI（必须）

你当前需求是 `mips (32-bit BE)`，建议先固定为：

- `mips-linux-uclibc`（推荐）
- 或 `mips-linux-gnu`

不要同时做 `mips/mips64`、`el/be`、`glibc/uclibc`，先打通一个组合。

---

## 2. 当前差距（仓库实况）

- 目前 RID 图偏向 `mips64`，`mips(32-bit)` 需要补 RID 与打包链路
- `NativeAOT` 主链路（`TargetArchitecture` / `ILCompiler` / `Runtime`）未实现 `MIPS`
- 没有现成 `NativeAOT` 的 `linux-mips*` runtime pack 可直接用

结论：需要补 **编译器目标架构 + 运行时 ABI/上下文 + 打包发布链路**。

---

## 3. Mono 到 NativeAOT 的参考映射

可直接参考你给的 `/home/mono` 中这些 MIPS 文件：

- `mono/mini/mini-mips.h`：寄存器与调用约定 → 对照 `src/coreclr/nativeaot/Runtime/regdisplay.h`、`src/coreclr/nativeaot/Common/src/Internal/Runtime/TransitionBlock.cs`
- `mono/mini/exceptions-mips.c`：异常/信号上下文 → 对照 `src/coreclr/nativeaot/Runtime/unix/NativeContext.h`、`src/coreclr/nativeaot/Runtime/unix/NativeContext.cpp`
- `mono/mini/tramp-mips.c`：trampoline/桩函数 → 对照 `src/coreclr/nativeaot/Runtime/ThunksMapping.cpp`、`src/coreclr/nativeaot/Runtime/inc/rhbinder.h`
- `mono/mini/cpu-mips.md`：指令模式 → 对照 `src/coreclr/tools/Common/Compiler/DependencyAnalysis/AssemblyStubNode.cs` 及目标发射器实现

注意：Mono MIPS 代码主要用于 ABI/上下文语义参考，不能直接复制替换 NativeAOT 后端。

---

## 4. 推荐实施顺序（最小闭环）

1. **Phase A: 架构识别与构建入口**
   - 加 `mips`（32-bit BE）的命令行识别和平台开关（先不追求可运行）
2. **Phase B: 编译器目标架构落地**
   - `TargetArchitecture` / `TargetDetails` / 对象写出（ELF machine、重定位）补齐
3. **Phase C: NativeAOT Runtime ABI**
   - `NativeContext`、`regdisplay`、`StackFrameIterator`、`UnwindHelpers` 完成 MIPS 实现
4. **Phase D: 打包与验证**
   - 生成 `linux-mips*` NativeAOT runtime pack，跑 `hello-world` 与最小 webapi

---

## 5. 快速扫描命令

先用仓库脚本生成差距报告：

```bash
cd /home/runtime
./analyze-nativeaot-mips-gap.sh
```

会输出一个单文件报告（默认在 `artifacts/log/`），便于上传与跟踪。

若要抓取 `SIGILL` 的单文件崩溃报告（包含 qemu trace、PC、符号和反汇编窗口）：

```bash
cd /home/runtime
./collect-nativeaot-mips-sigill.sh
```

---

## 6. 当前防误用开关（已加）

`ILCompiler` 现在对 `TargetArchitecture.MIPS` 默认 `fail-fast`，避免继续生成“可链接但不可执行”的伪 MIPS 二进制。

- 默认行为：直接报错并提示后端未实现
- 仅诊断场景可强制继续：

```bash
export DOTNET_MIPS_USE_ARM_BACKEND_FOR_EXPERIMENT=1
```

> 该开关仅用于抓日志/对比，不用于产线二进制。

`try-nativeaot-mipsbe-link.sh` 现在会做一个额外保护：

- 当 `DOTNET_MIPS_USE_ARM_BACKEND_FOR_EXPERIMENT=0` 时，若检测到 `libclrjit_universal_mips_x64.so` 实际仍是 ARM32 backend，会直接失败，防止误产出“伪 MIPS”可执行文件。
- 当 `DOTNET_MIPS_USE_ARM_BACKEND_FOR_EXPERIMENT=1` 时，会明确打印“diagnostics mode”提示，然后继续发布（仅用于诊断）。
- 默认模式现在是安全模式（`DOTNET_MIPS_USE_ARM_BACKEND_FOR_EXPERIMENT=0`）。
- 若你确实要强制把 ARM backend 复制成 MIPS 名称做对比实验，需显式设置：

```bash
export DOTNET_MIPS_USE_ARM_BACKEND_FOR_EXPERIMENT=1
export DOTNET_MIPS_FORCE_ARM_BACKEND_COPY=1
```

另外，`src/coreclr/jit` 现在会构建 `clrjit_universal_mips_${ARCH_HOST_NAME}` 的**源码 stub 库**（不再依赖“复制 ARM so 改名”），其行为是显式返回 `CORJIT_IMPLLIMITATION`，防止误生成假 MIPS 机器码。

如果你修改了 `ILCompiler` 代码（例如 `CorInfoImpl.cs`）后想确保改动生效，建议用下面命令重建工具：

```bash
./dotnet.sh build src/coreclr/tools/aot/ILCompiler/ILCompiler_inbuild.csproj \
  -c Release \
  -p:BuildInParallel=false \
  -p:NuGetAudit=false \
  -p:RestoreIgnoreFailedSources=true \
  -p:TreatWarningsAsErrors=false \
  -p:WarningsAsErrors= \
  -p:NoWarn=NU1900
```

`BuildInParallel=false` 是当前环境下的稳定选项，避免出现“Build FAILED 但 0 Error”的并行评估异常。

---

## 7. 建议的第一批代码文件（实际改动入口）

- `src/coreclr/tools/Common/TypeSystem/Common/TargetArchitecture.cs`
- `src/coreclr/tools/Common/TypeSystem/Common/TargetDetails.cs`
- `src/coreclr/tools/Common/CommandLineHelpers.cs`
- `src/coreclr/tools/aot/ILCompiler/ILCompilerRootCommand.cs`
- `src/coreclr/nativeaot/Directory.Build.props`
- `eng/Subsets.props`

> 你既然明确要 `mips 32-bit BE`，就直接按 `mips-linux-uclibc` 路线推进。

---

## 8. 2026-02-13 最新状态（本轮实测）

### 增量更新（本次）

- `src/coreclr/jit` 新增 `clrjit_universal_mips_${ARCH_HOST_NAME}` 源码 stub（`jitmipsstub.cpp`），不再依赖“复制 ARM so 改名”。
- `src/coreclr/jit/CMakeLists.txt` 针对 `CLR_CMAKE_TARGET_ARCH_MIPS` 改为直接构建 `clrjit` placeholder（`jitmipsstub.cpp`），避免误触发完整 RyuJIT 后端编译。
- `src/coreclr/inc/cordebuginfo.h`、`src/coreclr/inc/pedecoder.h`、`src/coreclr/inc/switches.h` 增补 `TARGET_MIPS` 基础分支，打通 `alljits` 构建前置头文件阻塞。
- `src/native/minipal/minipalconfig.h.in` 修复 `BIGENDIAN` 重定义冲突（与编译命令行 `-DBIGENDIAN` 共存）。
- `src/coreclr/jit/target.h` 补齐 `TARGET_MIPS` 分支，新增 `targetmips.h` 作为 MIPS 目标宏占位定义（寄存器集/ABI 宏脚手架）。
- 新增 `src/coreclr/jit/targetmips.cpp` 与 `Mips32Classifier` 脚手架（参数分类入口），并在 `jit/CMakeLists.txt` 增加 `mips` 目标源集路由。
- `try-nativeaot-mipsbe-link.sh` 默认改为安全模式（`DOTNET_MIPS_USE_ARM_BACKEND_FOR_EXPERIMENT=0`），避免误产物。
- `try-nativeaot-mipsbe-link.sh` 现在会优先复用 `artifacts/bin/coreclr/linux.x64.Release/libclrjit_universal_mips_x64.so` 自动回填到 `ILCompiler_inbuild` 输出目录，减少手工复制步骤。
- 当发布触发 MIPS 编译时，错误现在明确为 `PlatformNotSupportedException`（提示“placeholder JIT backend”），不再是泛化的 `InvalidProgramException`。

### 已完成

1. `nativeaot` 组件在 `linux-uclibc.mips` 下可稳定构建：

   ```bash
   ROOTFS_DIR=/ src/coreclr/build-runtime.sh -mips -release gcc -cross -os linux-uclibc -targetrid linux-mips -component nativeaot -cmakeargs "-DCLR_CMAKE_MIPS_NATIVEAOT_ONLY=1 -DFEATURE_DISTRO_AGNOSTIC_SSL=1 -DFEATURE_EVENT_TRACE=0 -DFEATURE_PERFTRACING=0 -DFEATURE_EVENTSOURCE_XPLAT=0"
   ```

2. `dotnet publish -p:PublishAot=true -r linux-mips` 已可**完整链接产出** `ELF32 MSB MIPS` 可执行文件（`try-nativeaot-mipsbe-link.sh`）。

3. `alljits` 关键构建链路已稳定：
   - `src/coreclr/build-runtime.sh -mips -release gcc -os linux-uclibc -hostarch x64 -hostos linux -targetrid linux-mips -subdir x64 -component alljits -cmakeargs "..."`
   - `src/coreclr/build-runtime.sh -x64 -release -component alljits`
   两条链路均可完成，且可产出 `libclrjit_universal_mips_x64.so`（placeholder）。

4. 运行时缺失符号（`RhpPInvoke` / `RhpThrowEx` / `NATIVE_CONTEXT::*` / `RhRegisterOSModule` 等）已通过 MIPS shim 与构建补丁打通链接层。

### 当前硬阻塞（仍未跑通 HelloWorld）

在 `qemu-mips-static` 运行时，程序进入托管初始化后触发 `SIGILL`（非法指令），现场位于：

- `S_P_CoreLib_Internal_Runtime_CompilerHelpers_StartupCodeHelpers__InitializeModules`
- `PC=0x004c06e8`（采样）

这不是工具链路径问题，而是**目标机器码本身不正确**。现有链路为了先打通编译使用了 ARM 兼容路径（`TARGET_ARM` fallback），导致生成的 managed native code 与 MIPS 指令集/ABI 不一致。

可观察到 `__managedcode` 中有明显 ARM 字节签名（如 `2de9`, `0df1`, `bde8`），在 MIPS 上必然触发 `SIGILL`。

### 结论

- 当前状态：**能编、能链、不能执行**（卡在真实 MIPS 指令级别）。
- 要跑通真正的 `mips32-be` HelloWorld，必须补齐：
  - `ILCompiler/RyuJIT` 的 MIPS 代码生成后端（或可替代的 MIPS 代码生成路径）；
  - 与其一致的 `NativeAOT Runtime` 调用约定、异常与 funclet 调用约定实现。

---

## 9. 2026-02-13（续）本轮增量

### 已完成（本轮）

- 恢复了 `alljits` 可编译基线（`linux-uclibc.mips`）：
  - 去掉了会触发 `unwind.cpp` MIPS 不支持路径的源集组合；
  - 保持 `gcinfo_unix_mips` 目标可构建；
  - `src/coreclr/build-runtime.sh ... -component alljits` 再次稳定通过。
- 解决了 `NativeAOT publish` 的第一层阻塞：
  - 之前 `libclrjit_universal_mips_x64.so` 在 `dlopen` 时因 `_ZN16CodeGenInterface8instInfoE` 未解析直接失败；
  - 新增 `src/coreclr/jit/mipsjitfallback.cpp`，补齐 MIPS 下缺失的 `CodeGen/Lowering/emitter` 符号占位定义，使 `ilc` 能真正进入后端调用阶段。
- 放开了 `CorInfoImpl` 的 MIPS 架构门禁：
  - `src/coreclr/tools/Common/JitInterface/CorInfoImpl.cs` 中 `TargetArchitecture.MIPS` 由抛 `PlatformNotSupportedException` 改为返回 `CORINFO_ARCH_MIPS`（仍保留 ARM fallback 诊断开关）。
- 更新了发布脚本：
  - `try-nativeaot-mipsbe-link.sh` 现在会在 `experimental alljits` 产物更新后自动回填 `ILCompiler_inbuild` 的 `libclrjit_universal_mips_x64.so`，避免手工复制旧库导致误判。

### 当前最新阻塞（已推进到真实后端入口）

- `dotnet publish -p:PublishAot=true -r linux-mips` 现在不再卡在 `dlopen`。
- 目前首个硬阻塞为：
  - `RyuJIT experimental MIPS backend reached unimplemented entrypoint: BuildNode`
- 这说明链路已经进入 `LinearScan::BuildNode`（寄存器分配建图）阶段；下一步必须实现 MIPS 的 LSRA `BuildNode`（或可行的同等实现），否则无法进入可执行代码生成。
