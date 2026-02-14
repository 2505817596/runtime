// Licensed to the .NET Foundation under one or more agreements.
// The .NET Foundation licenses this file to you under the MIT license.

#include <stddef.h>

#include "corjit.h"

#include <atomic>
#include <cstdio>
#include <cstring>

#if defined(_MSC_VER)
#define JIT_MIPS_DLLEXPORT __declspec(dllexport)
#else
#define JIT_MIPS_DLLEXPORT __attribute__((visibility("default")))
#endif

namespace
{
class MipsPlaceholderJit final : public ICorJitCompiler
{
public:
    CorJitResult compileMethod(ICorJitInfo* comp,
                               CORINFO_METHOD_INFO* info,
                               unsigned flags,
                               uint8_t** nativeEntry,
                               uint32_t* nativeSizeOfCode) override
    {
        (void)comp;
        (void)info;
        (void)flags;

        if (nativeEntry != nullptr)
        {
            *nativeEntry = nullptr;
        }

        if (nativeSizeOfCode != nullptr)
        {
            *nativeSizeOfCode = 0;
        }

        bool expected = false;
        if (s_reported.compare_exchange_strong(expected, true))
        {
            std::fprintf(stderr,
                         "NativeAOT MIPS codegen backend is not implemented in RyuJIT yet. "
                         "Refusing to emit fake target code.\n");
        }

        return CORJIT_IMPLLIMITATION;
    }

    void getVersionIdentifier(GUID* versionIdentifier) override
    {
        if (versionIdentifier != nullptr)
        {
            std::memcpy(versionIdentifier, &JITEEVersionIdentifier, sizeof(GUID));
        }
    }

    void setTargetOS(CORINFO_OS os) override
    {
        (void)os;
    }

private:
    std::atomic<bool> s_reported{false};
};

MipsPlaceholderJit g_mipsPlaceholderJit;
} // namespace

extern "C" JIT_MIPS_DLLEXPORT void jitStartup(ICorJitHost* jitHost)
{
    (void)jitHost;
}

extern "C" JIT_MIPS_DLLEXPORT ICorJitCompiler* getJit()
{
    return &g_mipsPlaceholderJit;
}

extern "C" JIT_MIPS_DLLEXPORT uint32_t getLikelyClasses(void* pLikelyClasses,
                                                         uint32_t maxLikelyClasses,
                                                         void* schema,
                                                         uint32_t countSchemaItems,
                                                         uint8_t* instrumentationData,
                                                         int ilOffset)
{
    (void)pLikelyClasses;
    (void)maxLikelyClasses;
    (void)schema;
    (void)countSchemaItems;
    (void)instrumentationData;
    (void)ilOffset;
    return 0;
}

extern "C" JIT_MIPS_DLLEXPORT uint32_t getLikelyMethods(void* pLikelyMethods,
                                                         uint32_t maxLikelyMethods,
                                                         void* schema,
                                                         uint32_t countSchemaItems,
                                                         uint8_t* instrumentationData,
                                                         int ilOffset)
{
    (void)pLikelyMethods;
    (void)maxLikelyMethods;
    (void)schema;
    (void)countSchemaItems;
    (void)instrumentationData;
    (void)ilOffset;
    return 0;
}
