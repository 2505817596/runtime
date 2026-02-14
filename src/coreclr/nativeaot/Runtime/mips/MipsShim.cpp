// Licensed to the .NET Foundation under one or more agreements.
// The .NET Foundation licenses this file to you under the MIT license.

#include "common.h"

#if defined(TARGET_MIPS) || defined(TARGET_MIPS64)

#include "CommonTypes.h"
#include "CommonMacros.h"
#include "daccess.h"
#include "rhassert.h"
#include "Pal.h"
#include "NativeContext.h"
#include "UnixSignals.h"
#include "cgroupcpu.h"
#include "thread.h"
#include "MethodTable.h"
#include "ObjectLayout.h"

#include <pthread.h>
#include <signal.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>

#define IGNORE_ARG(x) ((void)(x))

#define MIPS_FAILFAST_TRACE(tag) \
    do                           \
    {                            \
        if (getenv("DOTNET_MIPS_TRACE_FAILFAST") != nullptr) \
        {                        \
            fprintf(stderr, "MIPS-SHIM-FAILFAST %s\n", tag); \
            fflush(stderr);      \
        }                        \
    } while (0)

#if defined(__USE_MISC)
#define MIPS_UC_GREGS(mc) ((mc).gregs)
#define MIPS_UC_PC(mc)    ((mc).pc)
#else
#define MIPS_UC_GREGS(mc) ((mc).__gregs)
#define MIPS_UC_PC(mc)    ((mc).__pc)
#endif

static inline uint64_t& MipsReg(ucontext_t& context, int index)
{
    return (uint64_t&)MIPS_UC_GREGS(context.uc_mcontext)[index];
}

uint64_t& NATIVE_CONTEXT::Pc()  { return (uint64_t&)MIPS_UC_PC(ctx.uc_mcontext); }
uint64_t& NATIVE_CONTEXT::Sp()  { return MipsReg(ctx, 29); } // sp
uint64_t& NATIVE_CONTEXT::Lr()  { return MipsReg(ctx, 31); } // ra
uint64_t& NATIVE_CONTEXT::R0()  { return MipsReg(ctx, 4); }  // a0
uint64_t& NATIVE_CONTEXT::R1()  { return MipsReg(ctx, 5); }  // a1
uint64_t& NATIVE_CONTEXT::R2()  { return MipsReg(ctx, 6); }  // a2
uint64_t& NATIVE_CONTEXT::R3()  { return MipsReg(ctx, 7); }  // a3
uint64_t& NATIVE_CONTEXT::R4()  { return MipsReg(ctx, 16); } // s0
uint64_t& NATIVE_CONTEXT::R5()  { return MipsReg(ctx, 17); } // s1
uint64_t& NATIVE_CONTEXT::R6()  { return MipsReg(ctx, 18); } // s2
uint64_t& NATIVE_CONTEXT::R7()  { return MipsReg(ctx, 19); } // s3
uint64_t& NATIVE_CONTEXT::R8()  { return MipsReg(ctx, 20); } // s4
uint64_t& NATIVE_CONTEXT::R9()  { return MipsReg(ctx, 21); } // s5
uint64_t& NATIVE_CONTEXT::R10() { return MipsReg(ctx, 22); } // s6
uint64_t& NATIVE_CONTEXT::R11() { return MipsReg(ctx, 30); } // s8/fp
uint64_t& NATIVE_CONTEXT::R12() { return MipsReg(ctx, 23); } // s7

void InitializeCpuCGroup()
{
}

bool GetCpuLimit(uint32_t* val)
{
    if (val != nullptr)
    {
        *val = 0;
    }
    return false;
}

bool AddSignalHandler(int signal, SignalHandler handler, struct sigaction* previousAction)
{
    struct sigaction newAction;

    newAction.sa_flags     = SA_RESTART;
    newAction.sa_handler   = nullptr;
    newAction.sa_sigaction = handler;
    newAction.sa_flags |= SA_SIGINFO;
    sigemptyset(&newAction.sa_mask);

    if (sigaction(signal, nullptr, previousAction) == -1)
    {
        return false;
    }

    if ((previousAction != nullptr) && ((previousAction->sa_flags & SA_ONSTACK) != 0))
    {
        newAction.sa_flags |= SA_ONSTACK;
        newAction.sa_mask = previousAction->sa_mask;
    }

    if (sigaction(signal, &newAction, previousAction) == -1)
    {
        return false;
    }

    return true;
}

extern "C" bool RhRegisterOSModule(void* pModule,
    void* pvManagedCodeStartRange, uint32_t cbManagedCodeRange,
    void* pvUnboxingStubsStartRange, uint32_t cbUnboxingStubsRange,
    void** pClasslibFunctions, uint32_t nClasslibFunctions)
{
    IGNORE_ARG(pModule);
    IGNORE_ARG(pvManagedCodeStartRange);
    IGNORE_ARG(cbManagedCodeRange);
    IGNORE_ARG(pvUnboxingStubsStartRange);
    IGNORE_ARG(cbUnboxingStubsRange);
    IGNORE_ARG(pClasslibFunctions);
    IGNORE_ARG(nClasslibFunctions);
    return true;
}

extern "C" Object* RhpNewFast(MethodTable* pEEType);
extern "C" Object* RhpNewFinalizable(MethodTable* pEEType);
extern "C" Array* RhpNewArrayFast(MethodTable* pArrayEEType, intptr_t numElements);
extern "C" void RhpAssignRef(Object** dst, Object* ref);
extern "C" void RhpPInvoke2(PInvokeTransitionFrame* pFrame);
extern "C" void RhpPInvokeReturn2(PInvokeTransitionFrame* pFrame);

extern "C" Object* F_CALL_CONV RhpNewFastAlign8(MethodTable* pEEType)
{
    return RhpNewFast(pEEType);
}

extern "C" Object* F_CALL_CONV RhpNewFastMisalign(MethodTable* pEEType)
{
    return RhpNewFast(pEEType);
}

extern "C" Object* F_CALL_CONV RhpNewFinalizableAlign8(MethodTable* pEEType)
{
    return RhpNewFinalizable(pEEType);
}

extern "C" Array* F_CALL_CONV RhpNewArrayFastAlign8(MethodTable* pArrayEEType, intptr_t numElements)
{
    return RhpNewArrayFast(pArrayEEType, numElements);
}

extern "C" Array* F_CALL_CONV RhpNewPtrArrayFast(MethodTable* pArrayEEType, intptr_t numElements)
{
    return RhpNewArrayFast(pArrayEEType, numElements);
}

extern "C" void F_CALL_CONV RhpByRefAssignRef(Object** dst, Object* ref)
{
    RhpAssignRef(dst, ref);
}

extern "C" void F_CALL_CONV RhpPInvoke(PInvokeTransitionFrame* pFrame)
{
    RhpPInvoke2(pFrame);
}

extern "C" void F_CALL_CONV RhpPInvokeReturn(PInvokeTransitionFrame* pFrame)
{
    RhpPInvokeReturn2(pFrame);
}

extern "C" int64_t F_CALL_CONV RhpLMul(int64_t i, int64_t j)
{
    return i * j;
}

extern "C" uint64_t F_CALL_CONV RhpLRsz(uint64_t i, int32_t j)
{
    return i >> (j & 0x3f);
}

extern "C" int64_t F_CALL_CONV RhpLRsh(int64_t i, int32_t j)
{
    return i >> (j & 0x3f);
}

extern "C" int64_t F_CALL_CONV RhpLLsh(int64_t i, int32_t j)
{
    return i << (j & 0x3f);
}

extern "C" void F_CALL_CONV RhpThrowEx(Object* pExceptionObject)
{
    IGNORE_ARG(pExceptionObject);
    MIPS_FAILFAST_TRACE("RhpThrowEx");
    RhFailFast();
}

extern "C" void F_CALL_CONV RhpRethrow()
{
    MIPS_FAILFAST_TRACE("RhpRethrow");
    RhFailFast();
}

extern "C" void F_CALL_CONV RhpThrowEx2(Object* pExceptionObject)
{
    RhpThrowEx(pExceptionObject);
}

extern "C" void F_CALL_CONV RhpRethrow2()
{
    RhpRethrow();
}

extern "C" void F_CALL_CONV RhpGcProbeHijack()
{
    MIPS_FAILFAST_TRACE("RhpGcProbeHijack(no-op)");
}

extern "C" void* F_CALL_CONV RhpCallCatchFunclet(Object* exceptionObj, uint8_t* pHandlerIP, void* pvRegDisplay, ExInfo* pExInfo)
{
    IGNORE_ARG(exceptionObj);
    IGNORE_ARG(pHandlerIP);
    IGNORE_ARG(pvRegDisplay);
    IGNORE_ARG(pExInfo);
    MIPS_FAILFAST_TRACE("RhpCallCatchFunclet");
    RhFailFast();
    return nullptr;
}

extern "C" void* F_CALL_CONV RhpCallCatchFunclet2(Object* exceptionObj, uint8_t* pHandlerIP, void* pvRegDisplay, ExInfo* pExInfo)
{
    return RhpCallCatchFunclet(exceptionObj, pHandlerIP, pvRegDisplay, pExInfo);
}

extern "C" bool F_CALL_CONV RhpCallFilterFunclet(Object* exceptionObj, uint8_t* pFilterIP, void* pvRegDisplay)
{
    IGNORE_ARG(exceptionObj);
    IGNORE_ARG(pFilterIP);
    IGNORE_ARG(pvRegDisplay);
    MIPS_FAILFAST_TRACE("RhpCallFilterFunclet");
    RhFailFast();
    return false;
}

extern "C" bool F_CALL_CONV RhpCallFilterFunclet2(Object* exceptionObj, uint8_t* pFilterIP, void* pvRegDisplay)
{
    return RhpCallFilterFunclet(exceptionObj, pFilterIP, pvRegDisplay);
}

extern "C" void F_CALL_CONV RhpCallFinallyFunclet(uint8_t* pHandlerIP, void* pvRegDisplay)
{
    IGNORE_ARG(pHandlerIP);
    IGNORE_ARG(pvRegDisplay);
    MIPS_FAILFAST_TRACE("RhpCallFinallyFunclet");
    RhFailFast();
}

extern "C" void F_CALL_CONV RhpCallFinallyFunclet2(uint8_t* pHandlerIP, void* pvRegDisplay)
{
    RhpCallFinallyFunclet(pHandlerIP, pvRegDisplay);
}

extern "C" void QCALLTYPE NativeRuntimeEventSource_LogContentionStart(uint8_t ContentionFlags, uint16_t ClrInstanceID, intptr_t LockID, intptr_t AssociatedObjectID, uint64_t LockOwnerThreadID)
{
    IGNORE_ARG(ContentionFlags);
    IGNORE_ARG(ClrInstanceID);
    IGNORE_ARG(LockID);
    IGNORE_ARG(AssociatedObjectID);
    IGNORE_ARG(LockOwnerThreadID);
}

extern "C" void QCALLTYPE NativeRuntimeEventSource_LogContentionStop(uint8_t ContentionFlags, uint16_t ClrInstanceID, double DurationNs)
{
    IGNORE_ARG(ContentionFlags);
    IGNORE_ARG(ClrInstanceID);
    IGNORE_ARG(DurationNs);
}

extern "C" void QCALLTYPE NativeRuntimeEventSource_LogWaitHandleWaitStart(uint8_t WaitSource, intptr_t AssociatedObjectID, uint16_t ClrInstanceID)
{
    IGNORE_ARG(WaitSource);
    IGNORE_ARG(AssociatedObjectID);
    IGNORE_ARG(ClrInstanceID);
}

extern "C" void QCALLTYPE NativeRuntimeEventSource_LogWaitHandleWaitStop(uint16_t ClrInstanceID)
{
    IGNORE_ARG(ClrInstanceID);
}

static pthread_mutex_t g_mipsAtomicLock = PTHREAD_MUTEX_INITIALIZER;

extern "C" unsigned long long __sync_val_compare_and_swap_8(volatile void* ptr, unsigned long long oldval, unsigned long long newval)
{
    volatile unsigned long long* typedPtr = (volatile unsigned long long*)ptr;
    pthread_mutex_lock(&g_mipsAtomicLock);
    unsigned long long previous = *typedPtr;
    if (previous == oldval)
    {
        *typedPtr = newval;
    }
    pthread_mutex_unlock(&g_mipsAtomicLock);
    return previous;
}

extern "C" unsigned long long __atomic_exchange_8(volatile void* ptr, unsigned long long val, int memorder)
{
    IGNORE_ARG(memorder);
    volatile unsigned long long* typedPtr = (volatile unsigned long long*)ptr;
    pthread_mutex_lock(&g_mipsAtomicLock);
    unsigned long long previous = *typedPtr;
    *typedPtr = val;
    pthread_mutex_unlock(&g_mipsAtomicLock);
    return previous;
}

#endif // defined(TARGET_MIPS) || defined(TARGET_MIPS64)
