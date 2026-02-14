// Licensed to the .NET Foundation under one or more agreements.
// The .NET Foundation licenses this file to you under the MIT license.

// clang-format off

/*****************************************************************************/
/*****************************************************************************/
#ifndef REGDEF
#error Must define REGDEF macro before including this file
#endif
#ifndef REGALIAS
#define REGALIAS(alias, realname)
#endif

#define GPRMASK(x) (((uint64_t)1ULL) << (x))
#define FPRBASE    32
#define FPRMASK(x) (((uint64_t)1ULL) << ((x) + FPRBASE))

/*
REGDEF(name, rnum, mask, sname)
*/
REGDEF(R0,   0,  GPRMASK(0),  "r0")
REGDEF(R1,   1,  GPRMASK(1),  "r1")
REGDEF(R2,   2,  GPRMASK(2),  "r2")
REGDEF(R3,   3,  GPRMASK(3),  "r3")
REGDEF(R4,   4,  GPRMASK(4),  "r4")
REGDEF(R5,   5,  GPRMASK(5),  "r5")
REGDEF(R6,   6,  GPRMASK(6),  "r6")
REGDEF(R7,   7,  GPRMASK(7),  "r7")
REGDEF(R8,   8,  GPRMASK(8),  "r8")
REGDEF(R9,   9,  GPRMASK(9),  "r9")
REGDEF(R10, 10,  GPRMASK(10), "r10")
REGDEF(R11, 11,  GPRMASK(11), "r11")
REGDEF(R12, 12,  GPRMASK(12), "r12")
REGDEF(R13, 13,  GPRMASK(13), "r13")
REGDEF(R14, 14,  GPRMASK(14), "r14")
REGDEF(R15, 15,  GPRMASK(15), "r15")
REGDEF(R16, 16,  GPRMASK(16), "r16")
REGDEF(R17, 17,  GPRMASK(17), "r17")
REGDEF(R18, 18,  GPRMASK(18), "r18")
REGDEF(R19, 19,  GPRMASK(19), "r19")
REGDEF(R20, 20,  GPRMASK(20), "r20")
REGDEF(R21, 21,  GPRMASK(21), "r21")
REGDEF(R22, 22,  GPRMASK(22), "r22")
REGDEF(R23, 23,  GPRMASK(23), "r23")
REGDEF(R24, 24,  GPRMASK(24), "r24")
REGDEF(R25, 25,  GPRMASK(25), "r25")
REGDEF(R26, 26,  GPRMASK(26), "r26")
REGDEF(R27, 27,  GPRMASK(27), "r27")
REGDEF(R28, 28,  GPRMASK(28), "r28")
REGDEF(R29, 29,  GPRMASK(29), "r29")
REGDEF(R30, 30,  GPRMASK(30), "r30")
REGDEF(R31, 31,  GPRMASK(31), "r31")

REGDEF(F0,   0 + FPRBASE, FPRMASK(0),  "f0")
REGDEF(F1,   1 + FPRBASE, FPRMASK(1),  "f1")
REGDEF(F2,   2 + FPRBASE, FPRMASK(2),  "f2")
REGDEF(F3,   3 + FPRBASE, FPRMASK(3),  "f3")
REGDEF(F4,   4 + FPRBASE, FPRMASK(4),  "f4")
REGDEF(F5,   5 + FPRBASE, FPRMASK(5),  "f5")
REGDEF(F6,   6 + FPRBASE, FPRMASK(6),  "f6")
REGDEF(F7,   7 + FPRBASE, FPRMASK(7),  "f7")
REGDEF(F8,   8 + FPRBASE, FPRMASK(8),  "f8")
REGDEF(F9,   9 + FPRBASE, FPRMASK(9),  "f9")
REGDEF(F10, 10 + FPRBASE, FPRMASK(10), "f10")
REGDEF(F11, 11 + FPRBASE, FPRMASK(11), "f11")
REGDEF(F12, 12 + FPRBASE, FPRMASK(12), "f12")
REGDEF(F13, 13 + FPRBASE, FPRMASK(13), "f13")
REGDEF(F14, 14 + FPRBASE, FPRMASK(14), "f14")
REGDEF(F15, 15 + FPRBASE, FPRMASK(15), "f15")
REGDEF(F16, 16 + FPRBASE, FPRMASK(16), "f16")
REGDEF(F17, 17 + FPRBASE, FPRMASK(17), "f17")
REGDEF(F18, 18 + FPRBASE, FPRMASK(18), "f18")
REGDEF(F19, 19 + FPRBASE, FPRMASK(19), "f19")
REGDEF(F20, 20 + FPRBASE, FPRMASK(20), "f20")
REGDEF(F21, 21 + FPRBASE, FPRMASK(21), "f21")
REGDEF(F22, 22 + FPRBASE, FPRMASK(22), "f22")
REGDEF(F23, 23 + FPRBASE, FPRMASK(23), "f23")
REGDEF(F24, 24 + FPRBASE, FPRMASK(24), "f24")
REGDEF(F25, 25 + FPRBASE, FPRMASK(25), "f25")
REGDEF(F26, 26 + FPRBASE, FPRMASK(26), "f26")
REGDEF(F27, 27 + FPRBASE, FPRMASK(27), "f27")
REGDEF(F28, 28 + FPRBASE, FPRMASK(28), "f28")
REGDEF(F29, 29 + FPRBASE, FPRMASK(29), "f29")
REGDEF(F30, 30 + FPRBASE, FPRMASK(30), "f30")
REGDEF(F31, 31 + FPRBASE, FPRMASK(31), "f31")

REGALIAS(SP, R29)
REGALIAS(FP, R30)
REGALIAS(LR, R31)

#undef REG_R0
#define REG_R0 JITREG_R0
#undef REG_R1
#define REG_R1 JITREG_R1
#undef REG_R2
#define REG_R2 JITREG_R2
#undef REG_R3
#define REG_R3 JITREG_R3
#undef REG_R4
#define REG_R4 JITREG_R4
#undef REG_R5
#define REG_R5 JITREG_R5
#undef REG_R6
#define REG_R6 JITREG_R6
#undef REG_R7
#define REG_R7 JITREG_R7
#undef REG_R8
#define REG_R8 JITREG_R8
#undef REG_R9
#define REG_R9 JITREG_R9
#undef REG_R10
#define REG_R10 JITREG_R10
#undef REG_R11
#define REG_R11 JITREG_R11
#undef REG_R12
#define REG_R12 JITREG_R12
#undef REG_R13
#define REG_R13 JITREG_R13
#undef REG_R14
#define REG_R14 JITREG_R14
#undef REG_R15
#define REG_R15 JITREG_R15
#undef REG_R16
#define REG_R16 JITREG_R16
#undef REG_R17
#define REG_R17 JITREG_R17
#undef REG_R18
#define REG_R18 JITREG_R18
#undef REG_R19
#define REG_R19 JITREG_R19
#undef REG_R20
#define REG_R20 JITREG_R20
#undef REG_R21
#define REG_R21 JITREG_R21
#undef REG_R22
#define REG_R22 JITREG_R22
#undef REG_R23
#define REG_R23 JITREG_R23
#undef REG_R24
#define REG_R24 JITREG_R24
#undef REG_R25
#define REG_R25 JITREG_R25
#undef REG_R26
#define REG_R26 JITREG_R26
#undef REG_R27
#define REG_R27 JITREG_R27
#undef REG_R28
#define REG_R28 JITREG_R28
#undef REG_R29
#define REG_R29 JITREG_R29
#undef REG_R30
#define REG_R30 JITREG_R30
#undef REG_R31
#define REG_R31 JITREG_R31
#undef REG_F0
#define REG_F0 JITREG_F0
#undef REG_F1
#define REG_F1 JITREG_F1
#undef REG_F2
#define REG_F2 JITREG_F2
#undef REG_F3
#define REG_F3 JITREG_F3
#undef REG_F4
#define REG_F4 JITREG_F4
#undef REG_F5
#define REG_F5 JITREG_F5
#undef REG_F6
#define REG_F6 JITREG_F6
#undef REG_F7
#define REG_F7 JITREG_F7
#undef REG_F8
#define REG_F8 JITREG_F8
#undef REG_F9
#define REG_F9 JITREG_F9
#undef REG_F10
#define REG_F10 JITREG_F10
#undef REG_F11
#define REG_F11 JITREG_F11
#undef REG_F12
#define REG_F12 JITREG_F12
#undef REG_F13
#define REG_F13 JITREG_F13
#undef REG_F14
#define REG_F14 JITREG_F14
#undef REG_F15
#define REG_F15 JITREG_F15
#undef REG_F16
#define REG_F16 JITREG_F16
#undef REG_F17
#define REG_F17 JITREG_F17
#undef REG_F18
#define REG_F18 JITREG_F18
#undef REG_F19
#define REG_F19 JITREG_F19
#undef REG_F20
#define REG_F20 JITREG_F20
#undef REG_F21
#define REG_F21 JITREG_F21
#undef REG_F22
#define REG_F22 JITREG_F22
#undef REG_F23
#define REG_F23 JITREG_F23
#undef REG_F24
#define REG_F24 JITREG_F24
#undef REG_F25
#define REG_F25 JITREG_F25
#undef REG_F26
#define REG_F26 JITREG_F26
#undef REG_F27
#define REG_F27 JITREG_F27
#undef REG_F28
#define REG_F28 JITREG_F28
#undef REG_F29
#define REG_F29 JITREG_F29
#undef REG_F30
#define REG_F30 JITREG_F30
#undef REG_F31
#define REG_F31 JITREG_F31
#undef REG_SP
#define REG_SP JITREG_SP
#undef REG_FP
#define REG_FP JITREG_FP
#undef REG_LR
#define REG_LR JITREG_LR

#undef REG_STK
#define REG_STK JITREG_STK

// This must be last.
REGDEF(STK, 32 + FPRBASE, 0x0000, "STK")

/*****************************************************************************/
#undef REGDEF
#undef REGALIAS
#undef GPRMASK
#undef FPRBASE
#undef FPRMASK
/*****************************************************************************/

// clang-format on
