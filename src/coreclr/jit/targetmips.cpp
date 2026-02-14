// Licensed to the .NET Foundation under one or more agreements.
// The .NET Foundation licenses this file to you under the MIT license.

/*****************************************************************************/

#include "jitpch.h"
#ifdef _MSC_VER
#pragma hdrstop
#endif

#if defined(TARGET_MIPS)

#include "target.h"

const char*            Target::g_tgtCPUName           = "mips";
const Target::ArgOrder Target::g_tgtArgOrder          = ARG_ORDER_R2L;
const Target::ArgOrder Target::g_tgtUnmanagedArgOrder = ARG_ORDER_R2L;

// clang-format off
const regNumber intArgRegs [] = {REG_A0, REG_A1, REG_A2, REG_A3};
const regMaskTP intArgMasks[] = {RBM_A0, RBM_A1, RBM_A2, RBM_A3};

const regNumber fltArgRegs [] = {REG_FA0, REG_FA1, REG_FA2, REG_FA3};
const regMaskTP fltArgMasks[] = {RBM_FA0, RBM_FA1, RBM_FA2, RBM_FA3};
// clang-format on

//-----------------------------------------------------------------------------
// Mips32Classifier:
//   Construct a new instance of the MIPS32 ABI classifier.
//
// Parameters:
//   info - Info about the method being classified.
//
Mips32Classifier::Mips32Classifier(const ClassifierInfo& info)
    : m_info(info)
    , m_intRegs(intArgRegs, ArrLen(intArgRegs))
    , m_floatRegs(fltArgRegs, ArrLen(fltArgRegs))
{
    assert(!m_info.IsVarArgs);
}

//-----------------------------------------------------------------------------
// Classify:
//   Classify a parameter for the MIPS32 ABI.
//
// Parameters:
//   comp           - Compiler instance
//   type           - The type of the parameter
//   structLayout   - The layout of the struct. Expected to be non-null if
//                    varTypeIsStruct(type) is true.
//   wellKnownParam - Well known type of the parameter (if it may affect its ABI classification)
//
// Returns:
//   Classification information for the parameter.
//
ABIPassingInformation Mips32Classifier::Classify(Compiler*    comp,
                                                 var_types    type,
                                                 ClassLayout* structLayout,
                                                 WellKnownArg /*wellKnownParam*/)
{
    unsigned passedSize = varTypeIsStruct(type) ? structLayout->GetSize() : genTypeSize(type);
    bool     passedByRef = false;

    if (varTypeIsStruct(type) && (passedSize > MAX_PASS_MULTIREG_BYTES))
    {
        passedByRef = true;
        passedSize  = TARGET_POINTER_SIZE;
    }

    auto passOnStack = [this](unsigned offset, unsigned size) -> ABIPassingSegment {
        const unsigned stackAlignment = (size > TARGET_POINTER_SIZE) ? STACK_ALIGN : TARGET_POINTER_SIZE;
        m_stackArgSize                = roundUp(m_stackArgSize, stackAlignment);
        assert((m_stackArgSize % TARGET_POINTER_SIZE) == 0);
        ABIPassingSegment seg = ABIPassingSegment::OnStack(m_stackArgSize, offset, size);
        m_stackArgSize += roundUp(size, TARGET_POINTER_SIZE);
        return seg;
    };

    auto alignIntRegsForDoubleWord = [this]() {
        if (m_intRegs.Count() == 0)
        {
            return;
        }

        regNumber nextIntReg = m_intRegs.Peek();
        if (nextIntReg == REG_A1 || nextIntReg == REG_A3)
        {
            (void)m_intRegs.Dequeue();
        }
    };

    if (!varTypeIsStruct(type) && varTypeUsesFloatArgReg(type) && (m_floatRegs.Count() > 0))
    {
        ABIPassingSegment seg = ABIPassingSegment::InRegister(m_floatRegs.Dequeue(), 0, passedSize);
        return ABIPassingInformation::FromSegment(comp, passedByRef, seg);
    }

    if (passedSize > TARGET_POINTER_SIZE)
    {
        alignIntRegsForDoubleWord();
    }

    if (m_intRegs.Count() == 0)
    {
        ABIPassingSegment seg = passOnStack(0, passedSize);
        return ABIPassingInformation::FromSegment(comp, passedByRef, seg);
    }

    if (passedSize <= TARGET_POINTER_SIZE)
    {
        ABIPassingSegment seg = ABIPassingSegment::InRegister(m_intRegs.Dequeue(), 0, passedSize);
        return ABIPassingInformation::FromSegment(comp, passedByRef, seg);
    }

    assert(passedSize <= MAX_PASS_MULTIREG_BYTES);

    if (!varTypeIsStruct(type))
    {
        if (m_intRegs.Count() >= 2)
        {
            ABIPassingSegment head = ABIPassingSegment::InRegister(m_intRegs.Dequeue(), 0, TARGET_POINTER_SIZE);
            ABIPassingSegment tail =
                ABIPassingSegment::InRegister(m_intRegs.Dequeue(), TARGET_POINTER_SIZE, passedSize - TARGET_POINTER_SIZE);
            return ABIPassingInformation::FromSegments(comp, head, tail);
        }

        ABIPassingSegment seg = passOnStack(0, passedSize);
        return ABIPassingInformation::FromSegment(comp, passedByRef, seg);
    }

    ABIPassingSegment head = ABIPassingSegment::InRegister(m_intRegs.Dequeue(), 0, TARGET_POINTER_SIZE);
    ABIPassingSegment tail = (m_intRegs.Count() > 0)
                                 ? ABIPassingSegment::InRegister(m_intRegs.Dequeue(), TARGET_POINTER_SIZE,
                                                                 passedSize - TARGET_POINTER_SIZE)
                                 : passOnStack(TARGET_POINTER_SIZE, passedSize - TARGET_POINTER_SIZE);
    return ABIPassingInformation::FromSegments(comp, head, tail);
}

#endif // TARGET_MIPS
