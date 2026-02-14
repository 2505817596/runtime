// Licensed to the .NET Foundation under one or more agreements.
// The .NET Foundation licenses this file to you under the MIT license.
#pragma once

#if !defined(TARGET_MIPS)
#error The file should not be included for this platform.
#endif

// clang-format off
#define CORINFO_ARCH_TARGET      CORINFO_ARCH_MIPS

#define CPU_LOAD_STORE_ARCH      1
#define CPU_HAS_FP_SUPPORT       1
#define CPU_HAS_BYTE_REGS        0

#define FEATURE_FIXED_OUT_ARGS        1
#define FEATURE_STRUCTPROMOTE         1
#define FEATURE_MULTIREG_STRUCT_PROMOTE 1
#define FEATURE_FASTTAILCALL          0
#define FEATURE_TAILCALL_OPT          0
#define FEATURE_IMPLICIT_BYREFS       0
#define FEATURE_MULTIREG_ARGS_OR_RET  1
#define FEATURE_MULTIREG_ARGS         1
#define FEATURE_MULTIREG_RET          1
#define MAX_PASS_SINGLEREG_BYTES      8
#define MAX_PASS_MULTIREG_BYTES       8
#define MAX_RET_MULTIREG_BYTES        8
#define MAX_ARG_REG_COUNT             2
#define MAX_RET_REG_COUNT             2
#define MAX_MULTIREG_COUNT            2

#define NOGC_WRITE_BARRIERS      0
#define USER_ARGS_COME_LAST      1
#define TARGET_POINTER_SIZE      4
#define ETW_EBP_FRAMED           1

#define CSE_CONSTS               1
#define LOWER_DECOMPOSE_LONGS    1
#define EMIT_TRACK_STACK_DEPTH   1
#define EMIT_GENERATE_GCINFO     1

#define REG_V0                   REG_R2
#define REG_V1                   REG_R3
#define REG_A0                   REG_R4
#define REG_A1                   REG_R5
#define REG_A2                   REG_R6
#define REG_A3                   REG_R7
#define REG_T0                   REG_R8
#define REG_T1                   REG_R9
#define REG_T2                   REG_R10
#define REG_T3                   REG_R11
#define REG_T4                   REG_R12
#define REG_T5                   REG_R13
#define REG_T6                   REG_R14
#define REG_T7                   REG_R15
#define REG_S0                   REG_R16
#define REG_S1                   REG_R17
#define REG_S2                   REG_R18
#define REG_S3                   REG_R19
#define REG_S4                   REG_R20
#define REG_S5                   REG_R21
#define REG_S6                   REG_R22
#define REG_S7                   REG_R23
#define REG_T8                   REG_R24
#define REG_T9                   REG_R25
#define REG_K0                   REG_R26
#define REG_K1                   REG_R27
#define REG_GP                   REG_R28
#define REG_RA                   REG_R31

#define RBM_V0                   RBM_R2
#define RBM_V1                   RBM_R3
#define RBM_A0                   RBM_R4
#define RBM_A1                   RBM_R5
#define RBM_A2                   RBM_R6
#define RBM_A3                   RBM_R7
#define RBM_T0                   RBM_R8
#define RBM_T1                   RBM_R9
#define RBM_T2                   RBM_R10
#define RBM_T3                   RBM_R11
#define RBM_T4                   RBM_R12
#define RBM_T5                   RBM_R13
#define RBM_T6                   RBM_R14
#define RBM_T7                   RBM_R15
#define RBM_S0                   RBM_R16
#define RBM_S1                   RBM_R17
#define RBM_S2                   RBM_R18
#define RBM_S3                   RBM_R19
#define RBM_S4                   RBM_R20
#define RBM_S5                   RBM_R21
#define RBM_S6                   RBM_R22
#define RBM_S7                   RBM_R23
#define RBM_T8                   RBM_R24
#define RBM_T9                   RBM_R25
#define RBM_K0                   RBM_R26
#define RBM_K1                   RBM_R27
#define RBM_GP                   RBM_R28
#define RBM_RA                   RBM_R31

#define REG_FA0                  REG_F12
#define REG_FA1                  REG_F13
#define REG_FA2                  REG_F14
#define REG_FA3                  REG_F15
#define REG_FT0                  REG_F0
#define REG_FT1                  REG_F1
#define REG_FT2                  REG_F2
#define REG_FT3                  REG_F3

#define RBM_FA0                  RBM_F12
#define RBM_FA1                  RBM_F13
#define RBM_FA2                  RBM_F14
#define RBM_FA3                  RBM_F15
#define RBM_FT0                  RBM_F0
#define RBM_FT1                  RBM_F1
#define RBM_FT2                  RBM_F2
#define RBM_FT3                  RBM_F3

#define REG_FP_FIRST             REG_F0
#define REG_FP_LAST              REG_F31
#define FIRST_FP_ARGREG          REG_FA0
#define LAST_FP_ARGREG           REG_FA3
#define REG_FLTARG_0             REG_FA0
#define REG_FLTARG_1             REG_FA1
#define REG_FLTARG_2             REG_FA2
#define REG_FLTARG_3             REG_FA3

#define RBM_FLTARG_0             RBM_FA0
#define RBM_FLTARG_1             RBM_FA1
#define RBM_FLTARG_2             RBM_FA2
#define RBM_FLTARG_3             RBM_FA3

#define HAS_FIXED_REGISTER_SET   1
#define REGNUM_BITS              7
#define REGSIZE_BYTES            4
#define FP_REGSIZE_BYTES         8
#define FPSAVE_REGSIZE_BYTES     8
#define MIN_ARG_AREA_FOR_CALL    (4 * REGSIZE_BYTES)

#define CODE_ALIGN               2
#define STACK_ALIGN              8
#define USE_HELPERS_FOR_INT_DIV  1

#define FIRST_INT_CALLEE_SAVED   REG_S0
#define LAST_INT_CALLEE_SAVED    REG_S7
#define RBM_INT_CALLEE_SAVED     (RBM_S0|RBM_S1|RBM_S2|RBM_S3|RBM_S4|RBM_S5|RBM_S6|RBM_S7)
#define RBM_INT_CALLEE_TRASH     (RBM_V0|RBM_V1|RBM_A0|RBM_A1|RBM_A2|RBM_A3|RBM_T0|RBM_T1|RBM_T2|RBM_T3|RBM_T4|RBM_T5|RBM_T6|RBM_T7|RBM_T8|RBM_T9|RBM_RA)
#define FIRST_FLT_CALLEE_SAVED   REG_F20
#define LAST_FLT_CALLEE_SAVED    REG_F31
#define RBM_FLT_CALLEE_SAVED     (RBM_F20|RBM_F21|RBM_F22|RBM_F23|RBM_F24|RBM_F25|RBM_F26|RBM_F27|RBM_F28|RBM_F29|RBM_F30|RBM_F31)
#define RBM_FLT_CALLEE_TRASH     (RBM_F0|RBM_F1|RBM_F2|RBM_F3|RBM_F4|RBM_F5|RBM_F6|RBM_F7|RBM_F8|RBM_F9|RBM_F10|RBM_F11|RBM_F12|RBM_F13|RBM_F14|RBM_F15|RBM_F16|RBM_F17|RBM_F18|RBM_F19)

#define RBM_CALLEE_SAVED         (RBM_INT_CALLEE_SAVED | RBM_FLT_CALLEE_SAVED)
#define RBM_CALLEE_TRASH         (RBM_INT_CALLEE_TRASH | RBM_FLT_CALLEE_TRASH)

#define REG_DEFAULT_HELPER_CALL_TARGET REG_T9
#define RBM_DEFAULT_HELPER_CALL_TARGET RBM_T9

#define RBM_ALLINT               (RBM_R1|RBM_R2|RBM_R3|RBM_R4|RBM_R5|RBM_R6|RBM_R7|RBM_R8|RBM_R9|RBM_R10|RBM_R11|RBM_R12|RBM_R13|RBM_R14|RBM_R15|RBM_R16|RBM_R17|RBM_R18|RBM_R19|RBM_R20|RBM_R21|RBM_R22|RBM_R23|RBM_R24|RBM_R25|RBM_R26|RBM_R27|RBM_R28|RBM_R31)
#define RBM_ALLFLOAT             (RBM_F0|RBM_F1|RBM_F2|RBM_F3|RBM_F4|RBM_F5|RBM_F6|RBM_F7|RBM_F8|RBM_F9|RBM_F10|RBM_F11|RBM_F12|RBM_F13|RBM_F14|RBM_F15|RBM_F16|RBM_F17|RBM_F18|RBM_F19|RBM_F20|RBM_F21|RBM_F22|RBM_F23|RBM_F24|RBM_F25|RBM_F26|RBM_F27|RBM_F28|RBM_F29|RBM_F30|RBM_F31)
#define RBM_ALLDOUBLE            RBM_ALLFLOAT

#define REG_VAR_ORDER            REG_A0,REG_A1,REG_A2,REG_A3,REG_T0,REG_T1,REG_T2,REG_T3,REG_T4,REG_T5,REG_T6,REG_T7,REG_T8,REG_T9,REG_S0,REG_S1,REG_S2,REG_S3,REG_S4,REG_S5,REG_S6,REG_S7,REG_FP
#define REG_VAR_ORDER_FLT        REG_FT0,REG_FT1,REG_FT2,REG_FT3,REG_FA0,REG_FA1,REG_FA2,REG_FA3,REG_F16,REG_F17,REG_F18,REG_F19,REG_F20,REG_F21,REG_F22,REG_F23,REG_F24,REG_F25,REG_F26,REG_F27,REG_F28,REG_F29,REG_F30,REG_F31

#define CNT_CALLEE_SAVED         9
#define CNT_CALLEE_TRASH         17
#define CNT_CALLEE_ENREG         (CNT_CALLEE_SAVED - 1)

#define CNT_CALLEE_SAVED_FLOAT   12
#define CNT_CALLEE_TRASH_FLOAT   20
#define CNT_CALLEE_ENREG_FLOAT   CNT_CALLEE_SAVED_FLOAT

#define CNT_CALLEE_SAVED_MASK    0
#define CNT_CALLEE_TRASH_MASK    0
#define CNT_CALLEE_ENREG_MASK    CNT_CALLEE_SAVED_MASK

#define CALLEE_SAVED_REG_MAXSZ   (CNT_CALLEE_SAVED * REGSIZE_BYTES)
#define CALLEE_SAVED_FLOAT_MAXSZ (CNT_CALLEE_SAVED_FLOAT * FPSAVE_REGSIZE_BYTES)

#define REG_TMP_0                REG_T0
#define RBM_GSCOOKIE_TMP         (RBM_T0 | RBM_T1)

#define REG_SHIFT                REG_NA
#define RBM_SHIFT                RBM_ALLINT

#define REG_SCRATCH              REG_T9
#define REG_OPT_RSVD             REG_S7
#define RBM_OPT_RSVD             RBM_S7

#define REG_EXCEPTION_OBJECT     REG_A0
#define RBM_EXCEPTION_OBJECT     RBM_A0

#define REG_JUMP_THUNK_PARAM     REG_T9
#define RBM_JUMP_THUNK_PARAM     RBM_T9

#define REG_WRITE_BARRIER_DST          REG_A0
#define RBM_WRITE_BARRIER_DST          RBM_A0
#define REG_WRITE_BARRIER_SRC          REG_A1
#define RBM_WRITE_BARRIER_SRC          RBM_A1
#define REG_WRITE_BARRIER_DST_BYREF    REG_A0
#define RBM_WRITE_BARRIER_DST_BYREF    RBM_A0
#define REG_WRITE_BARRIER_SRC_BYREF    REG_A1
#define RBM_WRITE_BARRIER_SRC_BYREF    RBM_A1

#define RBM_CALLEE_TRASH_NOGC          (RBM_T0|RBM_T1|RBM_T2|RBM_T3|RBM_T4|RBM_T5|RBM_T6|RBM_T7|RBM_T8|RBM_T9|RBM_DEFAULT_HELPER_CALL_TARGET)
#define RBM_CALLEE_TRASH_WRITEBARRIER         (RBM_WRITE_BARRIER_DST | RBM_CALLEE_TRASH_NOGC)
#define RBM_CALLEE_GCTRASH_WRITEBARRIER       RBM_CALLEE_TRASH_NOGC
#define RBM_CALLEE_TRASH_WRITEBARRIER_BYREF   (RBM_WRITE_BARRIER_DST_BYREF | RBM_WRITE_BARRIER_SRC_BYREF | RBM_CALLEE_TRASH_NOGC)
#define RBM_CALLEE_GCTRASH_WRITEBARRIER_BYREF RBM_CALLEE_TRASH_NOGC

#define REG_PINVOKE_COOKIE_PARAM          REG_T0
#define RBM_PINVOKE_COOKIE_PARAM          RBM_T0
#define REG_PINVOKE_TARGET_PARAM          REG_T9
#define RBM_PINVOKE_TARGET_PARAM          RBM_T9

#define REG_SECRET_STUB_PARAM     REG_T9
#define RBM_SECRET_STUB_PARAM     RBM_T9

#define REG_R2R_INDIRECT_PARAM          REG_T9
#define RBM_R2R_INDIRECT_PARAM          RBM_T9
#define REG_INDIRECT_CALL_TARGET_REG    REG_T9

#define REG_FIRST                 REG_R0
#define REG_INT_FIRST             REG_R0
#define REG_INT_LAST              REG_R31
#define REG_INT_COUNT             (REG_INT_LAST - REG_INT_FIRST + 1)
#define REG_NEXT(reg)             ((regNumber)((unsigned)(reg) + 1))
#define REG_PREV(reg)             ((regNumber)((unsigned)(reg) - 1))

#define REG_PROFILER_ENTER_ARG_FUNC_ID    REG_T0
#define RBM_PROFILER_ENTER_ARG_FUNC_ID    RBM_T0
#define REG_PROFILER_ENTER_ARG_CALLER_SP  REG_T1
#define RBM_PROFILER_ENTER_ARG_CALLER_SP  RBM_T1
#define REG_PROFILER_LEAVE_ARG_FUNC_ID    REG_PROFILER_ENTER_ARG_FUNC_ID
#define RBM_PROFILER_LEAVE_ARG_FUNC_ID    RBM_PROFILER_ENTER_ARG_FUNC_ID
#define REG_PROFILER_LEAVE_ARG_CALLER_SP  REG_PROFILER_ENTER_ARG_CALLER_SP
#define RBM_PROFILER_LEAVE_ARG_CALLER_SP  RBM_PROFILER_ENTER_ARG_CALLER_SP

#define RBM_PROFILER_ENTER_TRASH     (RBM_CALLEE_TRASH & ~(RBM_ARG_REGS|RBM_FLTARG_REGS|RBM_FP))
#define RBM_PROFILER_LEAVE_TRASH     RBM_PROFILER_ENTER_TRASH
#define RBM_PROFILER_TAILCALL_TRASH  RBM_PROFILER_LEAVE_TRASH

#define REG_INTRET                REG_V0
#define RBM_INTRET                RBM_V0
#define REG_LNGRET                REG_V0
#define RBM_LNGRET                (RBM_V0 | RBM_V1)
#define REG_LNGRET_LO             REG_V0
#define REG_LNGRET_HI             REG_V1
#define RBM_LNGRET_LO             RBM_V0
#define RBM_LNGRET_HI             RBM_V1

#define REG_FLOATRET              REG_F0
#define RBM_FLOATRET              RBM_F0
#define RBM_DOUBLERET             (RBM_F0 | RBM_F1)

#define RBM_STOP_FOR_GC_TRASH     RBM_CALLEE_TRASH
#define RBM_INIT_PINVOKE_FRAME_TRASH  RBM_CALLEE_TRASH

#define RBM_VALIDATE_INDIRECT_CALL_TRASH RBM_INT_CALLEE_TRASH
#define REG_VALIDATE_INDIRECT_CALL_ADDR  REG_T0
#define REG_DISPATCH_INDIRECT_CALL_ADDR  REG_T1

#define REG_ASYNC_CONTINUATION_RET REG_A2
#define RBM_ASYNC_CONTINUATION_RET RBM_A2

#define REG_FPBASE                REG_FP
#define RBM_FPBASE                RBM_FP
#define STR_FPBASE                "fp"
#define REG_SPBASE                REG_SP
#define RBM_SPBASE                RBM_SP
#define STR_SPBASE                "sp"

#define FIRST_ARG_STACK_OFFS      (2 * REGSIZE_BYTES)

#define MAX_REG_ARG               4
#define MAX_FLOAT_REG_ARG         4
#define MAX_HFA_RET_SLOTS         4

#define REG_ARG_FIRST             REG_A0
#define REG_ARG_LAST              REG_A3
#define REG_ARG_FP_FIRST          REG_FA0
#define REG_ARG_FP_LAST           REG_FA3
#define INIT_ARG_STACK_SLOT       0

#define REG_ARG_0                 REG_A0
#define REG_ARG_1                 REG_A1
#define REG_ARG_2                 REG_A2
#define REG_ARG_3                 REG_A3

#define RBM_ARG_0                 RBM_A0
#define RBM_ARG_1                 RBM_A1
#define RBM_ARG_2                 RBM_A2
#define RBM_ARG_3                 RBM_A3

#define RBM_ARG_REGS              (RBM_ARG_0 | RBM_ARG_1 | RBM_ARG_2 | RBM_ARG_3)
#define RBM_FLTARG_REGS           (RBM_FA0 | RBM_FA1 | RBM_FA2 | RBM_FA3)

extern const regNumber intArgRegs [MAX_REG_ARG];
extern const regMaskTP intArgMasks[MAX_REG_ARG];

extern const regNumber fltArgRegs [MAX_FLOAT_REG_ARG];
extern const regMaskTP fltArgMasks[MAX_FLOAT_REG_ARG];

#define J_DIST_SMALL_MAX_NEG      (-32768)
#define J_DIST_SMALL_MAX_POS      (+32767)

#define B_DIST_SMALL_MAX_NEG      (-32768)
#define B_DIST_SMALL_MAX_POS      (+32767)

#define STACK_PROBE_BOUNDARY_THRESHOLD_BYTES 0
// clang-format on
