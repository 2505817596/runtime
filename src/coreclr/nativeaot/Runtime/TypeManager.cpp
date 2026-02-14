// Licensed to the .NET Foundation under one or more agreements.
// The .NET Foundation licenses this file to you under the MIT license.
#include "common.h"
#include "CommonTypes.h"
#include "CommonMacros.h"
#include "daccess.h"
#include "PalLimitedContext.h"
#include "Pal.h"
#include "holder.h"
#include "rhassert.h"
#include "slist.h"
#include "shash.h"
#include "rhbinder.h"
#include "regdisplay.h"
#include "StackFrameIterator.h"
#include "thread.h"
#include "event.h"
#include "threadstore.h"
#include "TypeManager.h"

/* static */
TypeManager * TypeManager::Create(HANDLE osModule, void * pModuleHeader, void** pClasslibFunctions, uint32_t nClasslibFunctions)
{
    auto IsLikelyReadyToRunHeader = [](void* candidate) -> bool {
        if (candidate == nullptr)
            return false;

        ReadyToRunHeader* header = (ReadyToRunHeader*)candidate;
        uint32_t signature = header->Signature;
        if (signature == ReadyToRunHeaderConstants::Signature)
            return true;
#if BIGENDIAN
        if (__builtin_bswap32(signature) == ReadyToRunHeaderConstants::Signature)
            return true;
#endif
        return false;
    };

    if (!IsLikelyReadyToRunHeader(pModuleHeader))
    {
        void* indirect = *(void**)pModuleHeader;
        if (IsLikelyReadyToRunHeader(indirect))
        {
            pModuleHeader = indirect;
        }
        else
        {
            uintptr_t indirectValue = (uintptr_t)indirect;
            if ((indirectValue >= 0x00400000u) && (indirectValue <= 0x00700000u))
            {
                using HeaderThunk = void* (*)();
                void* thunkResult = ((HeaderThunk)indirect)();
                if (IsLikelyReadyToRunHeader(thunkResult))
                {
                    pModuleHeader = thunkResult;
                }
            }
        }
    }

    ReadyToRunHeader * pReadyToRunHeader = (ReadyToRunHeader *)pModuleHeader;

#if BIGENDIAN
    if (pReadyToRunHeader->Signature != ReadyToRunHeaderConstants::Signature)
    {
        if (__builtin_bswap32(pReadyToRunHeader->Signature) == ReadyToRunHeaderConstants::Signature)
        {
            pReadyToRunHeader->Signature        = __builtin_bswap32(pReadyToRunHeader->Signature);
            pReadyToRunHeader->MajorVersion     = __builtin_bswap16(pReadyToRunHeader->MajorVersion);
            pReadyToRunHeader->MinorVersion     = __builtin_bswap16(pReadyToRunHeader->MinorVersion);
            pReadyToRunHeader->Flags            = __builtin_bswap32(pReadyToRunHeader->Flags);
            pReadyToRunHeader->NumberOfSections = __builtin_bswap16(pReadyToRunHeader->NumberOfSections);

            ModuleInfoRow* pModuleInfoRows = (ModuleInfoRow *)(pReadyToRunHeader + 1);
            for (int i = 0; i < pReadyToRunHeader->NumberOfSections; i++)
            {
                pModuleInfoRows[i].SectionId = (int32_t)__builtin_bswap32((uint32_t)pModuleInfoRows[i].SectionId);
                pModuleInfoRows[i].Flags     = (int32_t)__builtin_bswap32((uint32_t)pModuleInfoRows[i].Flags);
            }
        }
    }
#endif

    // Sanity check the signature magic
    ASSERT(pReadyToRunHeader->Signature == ReadyToRunHeaderConstants::Signature);
    if (pReadyToRunHeader->Signature != ReadyToRunHeaderConstants::Signature)
        return nullptr;

    // Only the current version is supported currently
    ASSERT((pReadyToRunHeader->MajorVersion == ReadyToRunHeaderConstants::CurrentMajorVersion) &&
           (pReadyToRunHeader->MinorVersion == ReadyToRunHeaderConstants::CurrentMinorVersion));

    if ((pReadyToRunHeader->MajorVersion != ReadyToRunHeaderConstants::CurrentMajorVersion) ||
        (pReadyToRunHeader->MinorVersion != ReadyToRunHeaderConstants::CurrentMinorVersion))
        return nullptr;

    return new (nothrow) TypeManager(osModule, pReadyToRunHeader, pClasslibFunctions, nClasslibFunctions);
}

TypeManager::TypeManager(HANDLE osModule, ReadyToRunHeader * pHeader, void** pClasslibFunctions, uint32_t nClasslibFunctions)
    : m_osModule(osModule), m_pHeader(pHeader),
      m_pClasslibFunctions(pClasslibFunctions), m_nClasslibFunctions(nClasslibFunctions)
{
    int length;
    m_pStaticsGCDataSection = (uint8_t*)GetModuleSection(ReadyToRunSectionType::GCStaticRegion, &length);
    m_pThreadStaticsDataSection = (uint8_t*)GetModuleSection(ReadyToRunSectionType::ThreadStaticRegion, &length);
}

void * TypeManager::GetModuleSection(ReadyToRunSectionType sectionId, int * length)
{
    ModuleInfoRow * pModuleInfoRows = (ModuleInfoRow *)(m_pHeader + 1);

    ASSERT(m_pHeader->EntrySize == sizeof(ModuleInfoRow));

    // TODO: Binary search
    for (int i = 0; i < m_pHeader->NumberOfSections; i++)
    {
        ModuleInfoRow * pCurrent = pModuleInfoRows + i;
        if ((int32_t)sectionId == pCurrent->SectionId)
        {
            *length = pCurrent->GetLength();
            return pCurrent->Start;
        }
    }

    *length = 0;
    return nullptr;
}

void * TypeManager::GetClasslibFunction(ClasslibFunctionId functionId)
{
    uint32_t id = (uint32_t)functionId;

    if (id >= m_nClasslibFunctions)
        return nullptr;

    return m_pClasslibFunctions[id];
}

bool TypeManager::ModuleInfoRow::HasEndPointer()
{
    return Flags & (int32_t)ModuleInfoFlags::HasEndPointer;
}

int TypeManager::ModuleInfoRow::GetLength()
{
    int length = 0;
    if (HasEndPointer())
    {
        length = (int)((uint8_t*)End - (uint8_t*)Start);
    }
    else
    {
        length = sizeof(void*);
    }

#if BIGENDIAN
    // Some startup paths currently surface swapped section lengths on MIPS BE.
    // If the computed length is implausibly large, prefer a byteswapped value
    // when it looks sane.
    if (length > 0x00FFFFFF)
    {
        int swapped = (int)__builtin_bswap32((uint32_t)length);
        if ((swapped > 0) && (swapped <= 0x00FFFFFF))
        {
            length = swapped;
        }
    }
#endif

    return length;
}

HANDLE TypeManager::GetOsModuleHandle()
{
    return m_osModule;
}

TypeManager* TypeManagerHandle::AsTypeManager()
{
    return (TypeManager*)_value;
}
