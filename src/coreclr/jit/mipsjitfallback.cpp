// Licensed to the .NET Foundation under one or more agreements.
// The .NET Foundation licenses this file to you under the MIT license.

#include "jitpch.h"
#ifdef _MSC_VER
#pragma hdrstop
#endif

#if defined(TARGET_MIPS)

#include "codegen.h"
#include "lower.h"

#include <cstdlib>
#include <cstdio>
#include <cstring>

namespace
{
[[noreturn]] void MipsBackendNotImplemented(const char* funcName)
{
    std::fprintf(stderr,
                 "RyuJIT experimental MIPS backend reached unimplemented entrypoint: %s\n",
                 funcName);
    std::abort();
}

GenTree* MipsNextOrNull(GenTree* node)
{
    if ((node != nullptr) && (node->gtNext == node))
    {
        return nullptr;
    }
    return (node == nullptr) ? nullptr : node->gtNext;
}

bool MipsTraceCodegenNodes()
{
    return std::getenv("DOTNET_MIPS_TRACE_CODEGEN_NODES") != nullptr;
}

const char* MipsOpName(genTreeOps op)
{
    static const char* s_names[] = {
#define GTNODE(en, st, cm, ivn, ok) #en,
#include "gtlist.h"
    };

    unsigned index = static_cast<unsigned>(op);
    return (index < ArrLen(s_names)) ? s_names[index] : "<unknown-op>";
}

const char* MipsCurrentMethodName(Compiler* comp)
{
    if ((comp == nullptr) || (comp->info.compMethodHnd == nullptr))
    {
        return "<unknown-method>";
    }

    const char* name = comp->eeGetMethodFullName(comp->info.compMethodHnd);
    return (name != nullptr) ? name : "<null-method-name>";
}

bool MipsTraceMethodEnabled(Compiler* comp)
{
    const char* filter = std::getenv("DOTNET_MIPS_TRACE_METHOD_FILTER");
    if ((filter == nullptr) || (*filter == '\0'))
    {
        return true;
    }

    const char* methodName = MipsCurrentMethodName(comp);
    return std::strstr(methodName, filter) != nullptr;
}

bool MipsFitsSigned16(ssize_t value)
{
    return (value >= -32768) && (value <= 32767);
}

void MipsEmitAdjustStackPointer(emitter* emit, int delta)
{
    while (delta != 0)
    {
        int chunk = delta;
        if (chunk > 32767)
        {
            chunk = 32767;
        }
        else if (chunk < -32768)
        {
            chunk = -32768;
        }

        emit->emitIns_R_I(INS_add, EA_PTRSIZE, REG_SPBASE, chunk);
        delta -= chunk;
    }
}

void MipsTraceNoop(const char* funcName)
{
    if (MipsTraceCodegenNodes())
    {
        std::fprintf(stderr, "MIPS-CODEGEN-NOOP %s\n", funcName);
        std::fflush(stderr);
    }
}

void MipsTraceNyi(const char* funcName)
{
    if (MipsTraceCodegenNodes())
    {
        std::fprintf(stderr, "MIPS-CODEGEN-NYI %s (temporary no-op)\n", funcName);
        std::fflush(stderr);
    }
}

uint32_t MipsEncodeR(unsigned rs, unsigned rt, unsigned rd, unsigned shamt, unsigned funct)
{
    return ((rs & 0x1Fu) << 21) | ((rt & 0x1Fu) << 16) | ((rd & 0x1Fu) << 11) | ((shamt & 0x1Fu) << 6) |
           (funct & 0x3Fu);
}

uint32_t MipsEncodeI(unsigned opcode, unsigned rs, unsigned rt, int16_t imm)
{
    return ((opcode & 0x3Fu) << 26) | ((rs & 0x1Fu) << 21) | ((rt & 0x1Fu) << 16) | (uint16_t)imm;
}

unsigned MipsRegOrZero(regNumber reg)
{
    unsigned raw = static_cast<unsigned>(reg);
    return (raw <= 31u) ? raw : 0u;
}

void MipsWriteWord(BYTE* dst, uint32_t word)
{
    // Current bring-up target is MIPS32 big-endian.
    // The cross-JIT itself runs on x64 little-endian host, so host endianness
    // macros are not reliable for deciding emitted target byte order here.
    dst[0] = (BYTE)((word >> 24) & 0xFF);
    dst[1] = (BYTE)((word >> 16) & 0xFF);
    dst[2] = (BYTE)((word >> 8) & 0xFF);
    dst[3] = (BYTE)(word & 0xFF);
}

bool MipsTryGetShiftAmountFromConst(GenTree* node, unsigned* shiftAmount)
{
    if ((node == nullptr) || !node->OperIs(GT_CNS_INT))
    {
        return false;
    }

    ssize_t value = node->AsIntConCommon()->IconValue();
    if (value < 0)
    {
        return false;
    }

    *shiftAmount = static_cast<unsigned>(value) & 31u;
    return true;
}

bool MipsTryGetPowerOfTwoShift(ssize_t value, unsigned* shiftAmount)
{
    if (value <= 0)
    {
        return false;
    }

    uint32_t unsignedValue = static_cast<uint32_t>(value);
    if ((unsignedValue & (unsignedValue - 1u)) != 0u)
    {
        return false;
    }

    unsigned shift = 0;
    while ((unsignedValue >>= 1) != 0u)
    {
        shift++;
    }

    *shiftAmount = shift;
    return true;
}

constexpr int MipsFrameHeaderSize = 4;
constexpr int MipsBelowSpScratchGap = 0;

void MipsNormalizeFrameBase(Compiler* compiler, regNumber* baseReg, target_ssize_t* displacement)
{
    if ((*baseReg == REG_FPBASE) && (compiler != nullptr))
    {
        const target_ssize_t frameAndOutgoing = (target_ssize_t)compiler->compLclFrameSize +
                                                (target_ssize_t)compiler->lvaOutgoingArgSpaceSize +
                                                (target_ssize_t)MipsFrameHeaderSize;
        *baseReg                              = REG_SPBASE;
        *displacement += frameAndOutgoing;
    }
}
} // namespace

const BYTE CodeGenInterface::instInfo[INS_count] = {};
// clang-format off
const GenConditionDesc GenConditionDesc::map[32]
{
    { },       // NONE
    { },       // 1
    { EJ_lt }, // SLT
    { EJ_le }, // SLE
    { EJ_ge }, // SGE
    { EJ_gt }, // SGT
    { EJ_mi }, // S
    { EJ_pl }, // NS

    { EJ_eq }, // EQ
    { EJ_ne }, // NE
    { EJ_lo }, // ULT
    { EJ_ls }, // ULE
    { EJ_hs }, // UGE
    { EJ_hi }, // UGT
    { EJ_hs }, // C
    { EJ_lo }, // NC

    { EJ_eq },                // FEQ
    { EJ_gt, GT_AND, EJ_lo }, // FNE
    { EJ_lo },                // FLT
    { EJ_ls },                // FLE
    { EJ_ge },                // FGE
    { EJ_gt },                // FGT
    { EJ_vs },                // O
    { EJ_vc },                // NO

    { EJ_eq, GT_OR, EJ_vs },  // FEQU
    { EJ_ne },                // FNEU
    { EJ_lt },                // FLTU
    { EJ_le },                // FLEU
    { EJ_hs },                // FGEU
    { EJ_hi },                // FGTU
    { },                      // P
    { },                      // NP
};
// clang-format on

bool emitter::emitIns_valid_imm_for_alu(int imm)
{
    return (imm >= -32768) && (imm <= 32767);
}

bool emitter::emitIns_valid_imm_for_mov(int imm)
{
    return (imm >= -32768) && (imm <= 32767);
}

bool emitter::emitIns_valid_imm_for_small_mov(regNumber reg, int imm, insFlags flags)
{
    (void)reg;
    (void)flags;
    return (imm >= -32768) && (imm <= 32767);
}

bool emitter::emitIns_valid_imm_for_add(int imm, insFlags flags)
{
    (void)flags;
    return (imm >= -32768) && (imm <= 32767);
}

bool emitter::emitIns_valid_imm_for_cmp(int imm, insFlags flags)
{
    (void)flags;
    return (imm >= -32768) && (imm <= 32767);
}

bool emitter::emitIns_valid_imm_for_add_sp(int imm)
{
    return (imm >= -32768) && (imm <= 32767);
}

bool emitter::emitIns_valid_imm_for_ldst_offset(int imm, emitAttr size)
{
    (void)size;
    return (imm >= -32768) && (imm <= 32767);
}

bool emitter::emitIns_valid_imm_for_vldst_offset(int imm)
{
    return (imm >= -32768) && (imm <= 32767);
}

void CodeGen::inst_SETCC(GenCondition condition, var_types type, regNumber dstReg)
{
    (void)condition;
    (void)type;
    (void)dstReg;
    MipsTraceNyi(__func__);
}

void CodeGen::genFnEpilog(BasicBlock* block)
{
    (void)block;
    const int frameSizeWithOutgoing =
        static_cast<int>(compiler->compLclFrameSize + compiler->lvaOutgoingArgSpaceSize);
    GetEmitter()->emitIns_R_AR(INS_ldr, EA_PTRSIZE, REG_RA, REG_SPBASE, 0);
    MipsEmitAdjustStackPointer(GetEmitter(), frameSizeWithOutgoing + MipsFrameHeaderSize);
    GetEmitter()->emitIns_R(INS_bx, EA_4BYTE, REG_RA);
    GetEmitter()->emitIns(INS_nop);
    if (std::getenv("DOTNET_MIPS_TRACE_CODEGEN_NODES") != nullptr)
    {
        std::fprintf(stderr, "MIPS-CODEGEN-NOOP %s\n", __func__);
        std::fflush(stderr);
    }
}

void CodeGen::genEHCatchRet(BasicBlock* block)
{
    (void)block;
    if (std::getenv("DOTNET_MIPS_TRACE_CODEGEN_NODES") != nullptr)
    {
        std::fprintf(stderr, "MIPS-CODEGEN-NOOP %s\n", __func__);
        std::fflush(stderr);
    }
}

BasicBlock* CodeGen::genCallFinally(BasicBlock* block)
{
    if (std::getenv("DOTNET_MIPS_TRACE_CODEGEN_NODES") != nullptr)
    {
        std::fprintf(stderr, "MIPS-CODEGEN-NOOP %s\n", __func__);
        std::fflush(stderr);
    }
    return block;
}

void CodeGen::genIntToIntCast(GenTreeCast* cast)
{
    GenTree* src = cast->CastOp();
    genConsumeRegs(src);

    regNumber dstReg = cast->GetRegNum();
    if (dstReg == REG_NA)
    {
        MipsTraceNyi("genIntToIntCast(dst)");
        return;
    }

    regNumber srcReg = src->GetRegNum();
    emitAttr  attr   = emitActualTypeSize(cast->TypeGet());
    if (attr == EA_UNKNOWN)
    {
        attr = EA_PTRSIZE;
    }

    if (srcReg == REG_NA)
    {
        if (src->isContainedIntOrIImmed())
        {
            srcReg = rsGetRsvdReg();
            instGen_Set_Reg_To_Imm(attr, srcReg, src->AsIntConCommon()->IconValue(), INS_FLAGS_DONT_CARE DEBUGARG(0)
                                       DEBUGARG(src->gtFlags));
        }
        else if (src->OperIsLocal())
        {
            srcReg = rsGetRsvdReg();
            emitAttr srcAttr = emitActualTypeSize(src->TypeGet());
            if (srcAttr == EA_UNKNOWN)
            {
                srcAttr = EA_PTRSIZE;
            }
            GetEmitter()->emitIns_R_S(ins_Load(src->TypeGet()), srcAttr, srcReg, src->AsLclVarCommon()->GetLclNum(),
                                      src->AsLclVarCommon()->GetLclOffs());
        }
        else if (src->OperIs(GT_IND))
        {
            GenTreeIndir* indir = src->AsIndir();
            GenTree*      addr  = indir->Addr();
            genConsumeAddress(addr);

            regNumber baseReg = addr->GetRegNum();
            if (baseReg == REG_NA && addr->isContainedIntOrIImmed())
            {
                baseReg = rsGetRsvdReg();
                instGen_Set_Reg_To_Imm(EA_PTRSIZE, baseReg, addr->AsIntConCommon()->IconValue(), INS_FLAGS_DONT_CARE
                                           DEBUGARG(0) DEBUGARG(addr->gtFlags));
            }

            if (baseReg != REG_NA)
            {
                srcReg = rsGetRsvdReg();
                emitAttr srcAttr = emitActualTypeSize(src->TypeGet());
                if (srcAttr == EA_UNKNOWN)
                {
                    srcAttr = EA_PTRSIZE;
                }
                GetEmitter()->emitIns_R_AR(ins_Load(src->TypeGet()), srcAttr, srcReg, baseReg, 0);
            }
        }
        else if (src->OperIs(GT_LONG))
        {
            GenTree* lo = src->AsOp()->gtOp1;
            if (lo->isContainedIntOrIImmed())
            {
                srcReg = rsGetRsvdReg();
                instGen_Set_Reg_To_Imm(attr, srcReg, lo->AsIntConCommon()->IconValue(), INS_FLAGS_DONT_CARE DEBUGARG(0)
                                           DEBUGARG(lo->gtFlags));
            }
            else
            {
                srcReg = lo->GetRegNum();
            }
        }
    }

    if (srcReg == REG_NA)
    {
        MipsTraceNyi("genIntToIntCast(src)");
        return;
    }

    GenIntCastDesc desc(cast);

    switch (desc.ExtendKind())
    {
        case GenIntCastDesc::COPY:
        {
            if (dstReg != srcReg)
            {
                GetEmitter()->emitIns_Mov(INS_mov, attr, dstReg, srcReg, false);
            }
            break;
        }

        case GenIntCastDesc::ZERO_EXTEND_SMALL_INT:
        {
            if (dstReg != srcReg)
            {
                GetEmitter()->emitIns_Mov(INS_mov, attr, dstReg, srcReg, false);
            }

            ssize_t mask = (desc.ExtendSrcSize() == 1) ? 0xFF : 0xFFFF;
            GetEmitter()->emitIns_R_I(INS_and, attr, dstReg, mask);
            break;
        }

        case GenIntCastDesc::SIGN_EXTEND_SMALL_INT:
        {
            if (dstReg != srcReg)
            {
                GetEmitter()->emitIns_Mov(INS_mov, attr, dstReg, srcReg, false);
            }

            unsigned shift = (desc.ExtendSrcSize() == 1) ? 24 : 16;
            GetEmitter()->emitIns_AR_R(INS_lsl, attr, dstReg, dstReg, static_cast<int>(shift));
            GetEmitter()->emitIns_AR_R(INS_asr, attr, dstReg, dstReg, static_cast<int>(shift));
            break;
        }

        default:
            MipsTraceNyi("genIntToIntCast(extend-kind)");
            if (dstReg != srcReg)
            {
                GetEmitter()->emitIns_Mov(INS_mov, attr, dstReg, srcReg, false);
            }
            break;
    }

    genProduceReg(cast);
}

void CodeGen::genAllocLclFrame(unsigned frameSize, regNumber initReg, bool* pInitRegZeroed, regMaskTP maskArgRegsLiveIn)
{
    (void)initReg;
    (void)pInitRegZeroed;
    (void)maskArgRegsLiveIn;
    const int totalFrameSize = static_cast<int>(frameSize + compiler->lvaOutgoingArgSpaceSize);
    MipsEmitAdjustStackPointer(GetEmitter(), -(totalFrameSize + MipsFrameHeaderSize));
    GetEmitter()->emitIns_AR_R(INS_str, EA_PTRSIZE, REG_RA, REG_SPBASE, 0);
    if (std::getenv("DOTNET_MIPS_TRACE_CODEGEN_NODES") != nullptr)
    {
        std::fprintf(stderr, "MIPS-CODEGEN-NOOP %s frameSize=%u outgoing=%u total=%d\n", __func__, frameSize,
                     static_cast<unsigned>(compiler->lvaOutgoingArgSpaceSize), totalFrameSize);
        std::fflush(stderr);
    }
}

void CodeGen::genFuncletEpilog()
{
    if (std::getenv("DOTNET_MIPS_TRACE_CODEGEN_NODES") != nullptr)
    {
        std::fprintf(stderr, "MIPS-CODEGEN-NOOP %s\n", __func__);
        std::fflush(stderr);
    }
}

void CodeGen::genFuncletProlog(BasicBlock* block)
{
    (void)block;
    if (std::getenv("DOTNET_MIPS_TRACE_CODEGEN_NODES") != nullptr)
    {
        std::fprintf(stderr, "MIPS-CODEGEN-NOOP %s\n", __func__);
        std::fflush(stderr);
    }
}

void CodeGen::genLongToIntCast(GenTree* treeNode)
{
    (void)treeNode;
    MipsTraceNyi(__func__);
}

void CodeGen::genEmitHelperCall(unsigned helper, int argSize, emitAttr retSize, regNumber callTarget)
{
    EmitCallParams params;

    CORINFO_CONST_LOOKUP helperFunction = compiler->compGetHelperFtn((CorInfoHelpFunc)helper);
    regMaskTP            killSet        = compiler->compHelperCallKillSet((CorInfoHelpFunc)helper);

    params.methHnd = compiler->eeFindHelper(helper);
    params.argSize = argSize;
    params.retSize = retSize;

    if (helperFunction.accessType == IAT_VALUE)
    {
        params.callType = EC_FUNC_TOKEN;
        params.addr     = helperFunction.addr;
    }
    else
    {
        assert(helperFunction.accessType == IAT_PVALUE);

        if (callTarget == REG_NA)
        {
            callTarget = REG_DEFAULT_HELPER_CALL_TARGET;
        }

        regMaskTP callTargetMask = genRegMask(callTarget);
        noway_assert((callTargetMask & killSet) == callTargetMask);

        instGen_Set_Reg_To_Imm(EA_HANDLE_CNS_RELOC, callTarget, (ssize_t)helperFunction.addr,
                               INS_FLAGS_DONT_CARE DEBUGARG(0) DEBUGARG(GTF_EMPTY));
        GetEmitter()->emitIns_R_AR(INS_ldr, EA_PTRSIZE, callTarget, callTarget, 0);
        regSet.verifyRegUsed(callTarget);

        params.callType = EC_INDIR_R;
        params.ireg     = callTarget;
        params.addr     = nullptr;
    }

    genEmitCallWithCurrentGC(params);
    regSet.verifyRegistersUsed(killSet);
}

void CodeGen::genFloatToIntCast(GenTree* treeNode)
{
    (void)treeNode;
    MipsTraceNyi(__func__);
}

void CodeGen::genIntToFloatCast(GenTree* treeNode)
{
    (void)treeNode;
    MipsTraceNyi(__func__);
}

void CodeGen::genCodeForTreeNode(GenTree* treeNode)
{
    regNumber targetReg  = treeNode->GetRegNum();
    var_types targetType = treeNode->TypeGet();

#ifdef DEBUG
    lastConsumedNode = nullptr;
#endif

    if (treeNode->IsReuseRegVal())
    {
        genCodeForReuseVal(treeNode);
        return;
    }

    if (treeNode->isContained())
    {
        return;
    }

    if (MipsTraceCodegenNodes() && MipsTraceMethodEnabled(compiler))
    {
        std::fprintf(stderr, "MIPS-CODEGEN-NODE method=%s op=%u(%s) node=%p reg=%d contained=%d\n",
                     MipsCurrentMethodName(compiler), static_cast<unsigned>(treeNode->OperGet()),
                     MipsOpName(treeNode->OperGet()), static_cast<void*>(treeNode),
                     static_cast<int>(treeNode->GetRegNum()), treeNode->isContained() ? 1 : 0);
        std::fflush(stderr);
    }

    switch (treeNode->OperGet())
    {
        case GT_CNS_INT:
            genSetRegToConst(targetReg, targetType, treeNode);
            genProduceReg(treeNode);
            break;

        case GT_CAST:
        {
            GenTreeCast* castNode = treeNode->AsCast();
            var_types    srcType  = genActualType(castNode->CastOp()->TypeGet());
            var_types    dstType  = genActualType(castNode->CastToType());

            if (!varTypeIsFloating(srcType) && !varTypeIsFloating(dstType))
            {
                genIntToIntCast(castNode);
            }
            else if (varTypeIsFloating(srcType) && varTypeIsIntegralOrI(dstType))
            {
                genFloatToIntCast(treeNode);
            }
            else if (varTypeIsIntegralOrI(srcType) && varTypeIsFloating(dstType))
            {
                genIntToFloatCast(treeNode);
            }
            else if (varTypeIsFloating(srcType) && varTypeIsFloating(dstType))
            {
                genFloatToFloatCast(treeNode);
            }
            else
            {
                MipsTraceNyi("genCodeForTreeNode::GT_CAST(float-mix)");
            }
            break;
        }

        case GT_LCL_ADDR:
            genCodeForLclAddr(treeNode->AsLclFld());
            break;

        case GT_LCL_FLD:
            genCodeForLclFld(treeNode->AsLclFld());
            break;

        case GT_LCL_VAR:
            genCodeForLclVar(treeNode->AsLclVar());
            break;

        case GT_STORE_LCL_VAR:
            genCodeForStoreLclVar(treeNode->AsLclVar());
            break;

        case GT_STORE_LCL_FLD:
        {
            GenTreeLclFld* storeNode = treeNode->AsLclFld();
            GenTree*       dataNode  = storeNode->Data();
            genConsumeRegs(dataNode);

            regNumber dataReg = dataNode->GetRegNum();
            if (dataReg == REG_NA)
            {
                if (dataNode->isContainedIntOrIImmed())
                {
                    if (dataNode->IsIntegralConst(0))
                    {
                        dataReg = REG_R0;
                    }
                    else
                    {
                        dataReg = rsGetRsvdReg();
                        instGen_Set_Reg_To_Imm(EA_PTRSIZE, dataReg, dataNode->AsIntConCommon()->IconValue(),
                                               INS_FLAGS_DONT_CARE DEBUGARG(0) DEBUGARG(dataNode->gtFlags));
                    }
                }
            }

            if (dataReg == REG_NA)
            {
                MipsTraceNyi("genCodeForTreeNode::GT_STORE_LCL_FLD(data)");
                break;
            }

            emitAttr attr = emitActualTypeSize(storeNode->TypeGet());
            if (attr == EA_UNKNOWN)
            {
                attr = EA_PTRSIZE;
            }

            GetEmitter()->emitIns_S_R(ins_Store(storeNode->TypeGet()), attr, dataReg, storeNode->GetLclNum(),
                                      storeNode->GetLclOffs());
            genUpdateLife(storeNode);
            break;
        }

        case GT_PUTARG_REG:
            genPutArgReg(treeNode->AsOp());
            break;

        case GT_PUTARG_STK:
            genPutArgStk(treeNode->AsPutArgStk());
            break;

        case GT_CALL:
            genCall(treeNode->AsCall());
            break;

        case GT_ADD:
        {
            GenTreeOp* addNode = treeNode->AsOp();
            GenTree*   op1     = addNode->gtOp1;
            GenTree*   op2     = addNode->gtOp2;

            genConsumeRegs(op1);
            genConsumeRegs(op2);

            regNumber dstReg = treeNode->GetRegNum();
            if (dstReg == REG_NA)
            {
                dstReg = op1->GetRegNum();
                if (dstReg == REG_NA)
                {
                    dstReg = rsGetRsvdReg();
                }
            }

            emitAttr attr = emitActualTypeSize(treeNode->TypeGet());
            if (attr == EA_UNKNOWN)
            {
                attr = EA_PTRSIZE;
            }

            bool op1Imm = op1->OperIs(GT_CNS_INT) || op1->isContainedIntOrIImmed();
            bool op2Imm = op2->OperIs(GT_CNS_INT) || op2->isContainedIntOrIImmed();

            if (op1Imm && op2Imm)
            {
                ssize_t sum = op1->AsIntConCommon()->IconValue() + op2->AsIntConCommon()->IconValue();
                instGen_Set_Reg_To_Imm(attr, dstReg, sum, INS_FLAGS_DONT_CARE DEBUGARG(0) DEBUGARG(GTF_EMPTY));
            }
            else if (op1Imm || op2Imm)
            {
                GenTree* regOp = op1Imm ? op2 : op1;
                GenTree* immOp = op1Imm ? op1 : op2;

                regNumber srcReg = regOp->GetRegNum();
                if (dstReg != srcReg)
                {
                    GetEmitter()->emitIns_Mov(INS_mov, attr, dstReg, srcReg, false);
                }

                ssize_t imm = immOp->AsIntConCommon()->IconValue();
                GetEmitter()->emitIns_AR_R(INS_lea, attr, dstReg, dstReg, static_cast<int>(imm));
            }
            else
            {
                regNumber src1Reg = op1->GetRegNum();
                regNumber src2Reg = op2->GetRegNum();
                if (dstReg != src1Reg)
                {
                    GetEmitter()->emitIns_Mov(INS_mov, attr, dstReg, src1Reg, false);
                }
                GetEmitter()->emitIns_R_R(INS_add, attr, dstReg, src2Reg);
            }

            genProduceReg(treeNode);
            break;
        }

        case GT_SUB:
        {
            GenTreeOp* subNode = treeNode->AsOp();
            GenTree*   op1     = subNode->gtOp1;
            GenTree*   op2     = subNode->gtOp2;

            genConsumeRegs(op1);
            genConsumeRegs(op2);

            regNumber dstReg = treeNode->GetRegNum();
            if (dstReg == REG_NA)
            {
                dstReg = op1->GetRegNum();
                if (dstReg == REG_NA)
                {
                    dstReg = rsGetRsvdReg();
                }
            }

            emitAttr attr = emitActualTypeSize(treeNode->TypeGet());
            if (attr == EA_UNKNOWN)
            {
                attr = EA_PTRSIZE;
            }

            bool op1Imm = op1->OperIs(GT_CNS_INT) || op1->isContainedIntOrIImmed();
            bool op2Imm = op2->OperIs(GT_CNS_INT) || op2->isContainedIntOrIImmed();

            if (op1Imm && op2Imm)
            {
                ssize_t diff = op1->AsIntConCommon()->IconValue() - op2->AsIntConCommon()->IconValue();
                instGen_Set_Reg_To_Imm(attr, dstReg, diff, INS_FLAGS_DONT_CARE DEBUGARG(0) DEBUGARG(GTF_EMPTY));
            }
            else if (op2Imm)
            {
                regNumber srcReg = op1->GetRegNum();
                if (dstReg != srcReg)
                {
                    GetEmitter()->emitIns_Mov(INS_mov, attr, dstReg, srcReg, false);
                }
                GetEmitter()->emitIns_R_I(INS_sub, attr, dstReg, op2->AsIntConCommon()->IconValue());
            }
            else
            {
                regNumber rhsReg = op2->GetRegNum();
                if (op1Imm)
                {
                    instGen_Set_Reg_To_Imm(attr, dstReg, op1->AsIntConCommon()->IconValue(),
                                           INS_FLAGS_DONT_CARE DEBUGARG(0) DEBUGARG(op1->gtFlags));
                }
                else
                {
                    regNumber lhsReg = op1->GetRegNum();
                    if (dstReg != lhsReg)
                    {
                        GetEmitter()->emitIns_Mov(INS_mov, attr, dstReg, lhsReg, false);
                    }
                }

                if (rhsReg == REG_NA)
                {
                    MipsTraceNyi("genCodeForTreeNode::GT_SUB(rhs)");
                    break;
                }

                GetEmitter()->emitIns_R_R(INS_sub, attr, dstReg, rhsReg);
            }

            genProduceReg(treeNode);
            break;
        }

        case GT_NEG:
        {
            GenTree* op1 = treeNode->AsOp()->gtOp1;
            genConsumeRegs(op1);

            regNumber dstReg = treeNode->GetRegNum();
            if (dstReg == REG_NA)
            {
                dstReg = rsGetRsvdReg();
            }

            emitAttr attr = emitActualTypeSize(treeNode->TypeGet());
            if (attr == EA_UNKNOWN)
            {
                attr = EA_PTRSIZE;
            }

            if (op1->isContainedIntOrIImmed())
            {
                instGen_Set_Reg_To_Imm(attr, dstReg, -op1->AsIntConCommon()->IconValue(), INS_FLAGS_DONT_CARE
                                           DEBUGARG(0) DEBUGARG(op1->gtFlags));
            }
            else
            {
                regNumber srcReg = op1->GetRegNum();
                if (srcReg == REG_NA)
                {
                    MipsTraceNyi("genCodeForTreeNode::GT_NEG(src)");
                    break;
                }

                if (dstReg == srcReg)
                {
                    regNumber tmpReg = rsGetRsvdReg();
                    GetEmitter()->emitIns_Mov(INS_mov, attr, tmpReg, srcReg, false);
                    srcReg = tmpReg;
                }

                instGen_Set_Reg_To_Imm(attr, dstReg, 0, INS_FLAGS_DONT_CARE DEBUGARG(0) DEBUGARG(GTF_EMPTY));
                GetEmitter()->emitIns_R_R(INS_sub, attr, dstReg, srcReg);
            }

            genProduceReg(treeNode);
            break;
        }

        case GT_AND:
        {
            GenTreeOp* andNode = treeNode->AsOp();
            GenTree*   op1     = andNode->gtOp1;
            GenTree*   op2     = andNode->gtOp2;

            genConsumeRegs(op1);
            genConsumeRegs(op2);

            regNumber dstReg = treeNode->GetRegNum();
            if (dstReg == REG_NA)
            {
                dstReg = op1->GetRegNum();
                if (dstReg == REG_NA)
                {
                    dstReg = rsGetRsvdReg();
                }
            }

            emitAttr attr = emitActualTypeSize(treeNode->TypeGet());
            if (attr == EA_UNKNOWN)
            {
                attr = EA_PTRSIZE;
            }

            bool op1Imm = op1->OperIs(GT_CNS_INT) || op1->isContainedIntOrIImmed();
            bool op2Imm = op2->OperIs(GT_CNS_INT) || op2->isContainedIntOrIImmed();

            if (op1Imm && op2Imm)
            {
                ssize_t value = op1->AsIntConCommon()->IconValue() & op2->AsIntConCommon()->IconValue();
                instGen_Set_Reg_To_Imm(attr, dstReg, value, INS_FLAGS_DONT_CARE DEBUGARG(0) DEBUGARG(GTF_EMPTY));
            }
            else if (op1Imm || op2Imm)
            {
                GenTree*  regOp  = op1Imm ? op2 : op1;
                GenTree*  immOp  = op1Imm ? op1 : op2;
                regNumber srcReg = regOp->GetRegNum();
                if (dstReg != srcReg)
                {
                    GetEmitter()->emitIns_Mov(INS_mov, attr, dstReg, srcReg, false);
                }

                ssize_t imm = immOp->AsIntConCommon()->IconValue();
                if ((imm >= 0) && (imm <= 0xFFFF))
                {
                    GetEmitter()->emitIns_R_I(INS_and, attr, dstReg, static_cast<int>(imm));
                }
                else
                {
                    regNumber maskReg = rsGetRsvdReg();
                    if (maskReg == dstReg)
                    {
                        maskReg = REG_R1;
                    }
                    instGen_Set_Reg_To_Imm(attr, maskReg, imm, INS_FLAGS_DONT_CARE DEBUGARG(0) DEBUGARG(GTF_EMPTY));
                    GetEmitter()->emitIns_R_R(INS_and, attr, dstReg, maskReg);
                }
            }
            else
            {
                regNumber src1Reg = op1->GetRegNum();
                regNumber src2Reg = op2->GetRegNum();
                if (dstReg != src1Reg)
                {
                    GetEmitter()->emitIns_Mov(INS_mov, attr, dstReg, src1Reg, false);
                }
                GetEmitter()->emitIns_R_R(INS_and, attr, dstReg, src2Reg);
            }

            genProduceReg(treeNode);
            break;
        }

        case GT_OR:
        {
            GenTreeOp* orNode = treeNode->AsOp();
            GenTree*   op1    = orNode->gtOp1;
            GenTree*   op2    = orNode->gtOp2;

            genConsumeRegs(op1);
            genConsumeRegs(op2);

            regNumber dstReg = treeNode->GetRegNum();
            if (dstReg == REG_NA)
            {
                dstReg = op1->GetRegNum();
                if (dstReg == REG_NA)
                {
                    dstReg = rsGetRsvdReg();
                }
            }

            emitAttr attr = emitActualTypeSize(treeNode->TypeGet());
            if (attr == EA_UNKNOWN)
            {
                attr = EA_PTRSIZE;
            }

            bool op1Imm = op1->OperIs(GT_CNS_INT) || op1->isContainedIntOrIImmed();
            bool op2Imm = op2->OperIs(GT_CNS_INT) || op2->isContainedIntOrIImmed();

            if (op1Imm && op2Imm)
            {
                ssize_t value = op1->AsIntConCommon()->IconValue() | op2->AsIntConCommon()->IconValue();
                instGen_Set_Reg_To_Imm(attr, dstReg, value, INS_FLAGS_DONT_CARE DEBUGARG(0) DEBUGARG(GTF_EMPTY));
            }
            else
            {
                regNumber lhsReg = REG_NA;
                regNumber rhsReg = REG_NA;

                if (op1Imm)
                {
                    lhsReg = rsGetRsvdReg();
                    instGen_Set_Reg_To_Imm(attr, lhsReg, op1->AsIntConCommon()->IconValue(),
                                           INS_FLAGS_DONT_CARE DEBUGARG(0) DEBUGARG(op1->gtFlags));
                }
                else
                {
                    lhsReg = op1->GetRegNum();
                }

                if (op2Imm)
                {
                    rhsReg = rsGetRsvdReg();
                    if (rhsReg == lhsReg)
                    {
                        rhsReg = REG_R1;
                    }
                    instGen_Set_Reg_To_Imm(attr, rhsReg, op2->AsIntConCommon()->IconValue(),
                                           INS_FLAGS_DONT_CARE DEBUGARG(0) DEBUGARG(op2->gtFlags));
                }
                else
                {
                    rhsReg = op2->GetRegNum();
                }

                if ((lhsReg == REG_NA) || (rhsReg == REG_NA))
                {
                    MipsTraceNyi("genCodeForTreeNode::GT_OR(reg)");
                    break;
                }

                if (dstReg != lhsReg)
                {
                    GetEmitter()->emitIns_Mov(INS_mov, attr, dstReg, lhsReg, false);
                }

                regNumber andReg = rsGetRsvdReg();
                if (andReg == dstReg)
                {
                    andReg = REG_R1;
                }
                GetEmitter()->emitIns_Mov(INS_mov, attr, andReg, dstReg, false);
                GetEmitter()->emitIns_R_R(INS_and, attr, andReg, rhsReg);
                GetEmitter()->emitIns_R_R(INS_add, attr, dstReg, rhsReg);
                GetEmitter()->emitIns_R_R(INS_sub, attr, dstReg, andReg);
            }

            genProduceReg(treeNode);
            break;
        }

        case GT_NOT:
        {
            GenTreeOp* notNode = treeNode->AsOp();
            GenTree*   op1     = notNode->gtOp1;

            genConsumeRegs(op1);

            regNumber dstReg = treeNode->GetRegNum();
            if (dstReg == REG_NA)
            {
                dstReg = rsGetRsvdReg();
            }

            emitAttr attr = emitActualTypeSize(treeNode->TypeGet());
            if (attr == EA_UNKNOWN)
            {
                attr = EA_PTRSIZE;
            }

            if (op1->OperIs(GT_CNS_INT) || op1->isContainedIntOrIImmed())
            {
                ssize_t value = ~op1->AsIntConCommon()->IconValue();
                instGen_Set_Reg_To_Imm(attr, dstReg, value, INS_FLAGS_DONT_CARE DEBUGARG(0) DEBUGARG(op1->gtFlags));
            }
            else
            {
                regNumber srcReg = op1->GetRegNum();
                if (srcReg == REG_NA)
                {
                    MipsTraceNyi("genCodeForTreeNode::GT_NOT(src)");
                    break;
                }

                regNumber workReg = srcReg;
                if (workReg == dstReg)
                {
                    workReg = rsGetRsvdReg();
                    if (workReg == dstReg)
                    {
                        workReg = REG_R1;
                    }
                    GetEmitter()->emitIns_Mov(INS_mov, attr, workReg, srcReg, false);
                }

                instGen_Set_Reg_To_Imm(attr, dstReg, -1, INS_FLAGS_DONT_CARE DEBUGARG(0) DEBUGARG(GTF_EMPTY));
                GetEmitter()->emitIns_R_R(INS_sub, attr, dstReg, workReg);
            }

            genProduceReg(treeNode);
            break;
        }

        case GT_MUL:
        {
            GenTreeOp* mulNode = treeNode->AsOp();
            GenTree*   op1     = mulNode->gtOp1;
            GenTree*   op2     = mulNode->gtOp2;

            genConsumeRegs(op1);
            genConsumeRegs(op2);

            regNumber dstReg = treeNode->GetRegNum();
            if (dstReg == REG_NA)
            {
                dstReg = op1->GetRegNum();
                if (dstReg == REG_NA)
                {
                    dstReg = rsGetRsvdReg();
                }
            }

            emitAttr attr = emitActualTypeSize(treeNode->TypeGet());
            if (attr == EA_UNKNOWN)
            {
                attr = EA_PTRSIZE;
            }

            bool op1Imm = op1->OperIs(GT_CNS_INT) || op1->isContainedIntOrIImmed();
            bool op2Imm = op2->OperIs(GT_CNS_INT) || op2->isContainedIntOrIImmed();

            if (op1Imm && op2Imm)
            {
                ssize_t product = op1->AsIntConCommon()->IconValue() * op2->AsIntConCommon()->IconValue();
                instGen_Set_Reg_To_Imm(attr, dstReg, product, INS_FLAGS_DONT_CARE DEBUGARG(0) DEBUGARG(GTF_EMPTY));
                genProduceReg(treeNode);
                break;
            }

            GenTree*   regOp    = op1Imm ? op2 : op1;
            GenTree*   otherOp  = op1Imm ? op1 : op2;
            regNumber  srcReg   = regOp->GetRegNum();
            regNumber  tempReg  = REG_NA;
            const bool hasConst = op1Imm || op2Imm;

            if (dstReg != srcReg)
            {
                GetEmitter()->emitIns_Mov(INS_mov, attr, dstReg, srcReg, false);
            }

            if (hasConst)
            {
                ssize_t  multiplier = otherOp->AsIntConCommon()->IconValue();
                unsigned shift      = 0;

                if (multiplier == 0)
                {
                    instGen_Set_Reg_To_Imm(attr, dstReg, 0, INS_FLAGS_DONT_CARE DEBUGARG(0) DEBUGARG(GTF_EMPTY));
                }
                else if (multiplier == 1)
                {
                    // already copied above
                }
                else if (MipsTryGetPowerOfTwoShift(multiplier, &shift))
                {
                    GetEmitter()->emitIns_AR_R(INS_lsl, attr, dstReg, dstReg, static_cast<int>(shift));
                }
                else if ((multiplier > 1) && (multiplier <= 8))
                {
                    tempReg = rsGetRsvdReg();
                    GetEmitter()->emitIns_Mov(INS_mov, attr, tempReg, dstReg, false);
                    for (ssize_t i = 1; i < multiplier; i++)
                    {
                        GetEmitter()->emitIns_R_R(INS_add, attr, dstReg, tempReg);
                    }
                }
                else
                {
                    regNumber mulReg = rsGetRsvdReg();
                    if (mulReg == dstReg)
                    {
                        mulReg = REG_R1;
                    }
                    instGen_Set_Reg_To_Imm(attr, mulReg, multiplier, INS_FLAGS_DONT_CARE DEBUGARG(0)
                                               DEBUGARG(otherOp->gtFlags));
                    GetEmitter()->emitIns_R_R(INS_mul, attr, dstReg, mulReg);
                }
            }
            else
            {
                regNumber rhsReg = otherOp->GetRegNum();
                if (rhsReg == REG_NA)
                {
                    MipsTraceNyi("genCodeForTreeNode::GT_MUL(variable)");
                    break;
                }
                GetEmitter()->emitIns_R_R(INS_mul, attr, dstReg, rhsReg);
            }

            genProduceReg(treeNode);
            break;
        }

        case GT_LSH:
        {
            GenTreeOp* shiftNode = treeNode->AsOp();
            GenTree*   op1       = shiftNode->gtOp1;
            GenTree*   op2       = shiftNode->gtOp2;

            genConsumeRegs(op1);
            genConsumeRegs(op2);

            regNumber dstReg = treeNode->GetRegNum();
            if (dstReg == REG_NA)
            {
                dstReg = op1->GetRegNum();
                if (dstReg == REG_NA)
                {
                    dstReg = rsGetRsvdReg();
                }
            }

            emitAttr attr = emitActualTypeSize(treeNode->TypeGet());
            if (attr == EA_UNKNOWN)
            {
                attr = EA_PTRSIZE;
            }

            regNumber srcReg = op1->GetRegNum();
            if (dstReg != srcReg)
            {
                GetEmitter()->emitIns_Mov(INS_mov, attr, dstReg, srcReg, false);
            }

            unsigned shiftAmount = 0;
            if (MipsTryGetShiftAmountFromConst(op2, &shiftAmount))
            {
                if (shiftAmount != 0)
                {
                    GetEmitter()->emitIns_AR_R(INS_lsl, attr, dstReg, dstReg, static_cast<int>(shiftAmount));
                }
            }
            else
            {
                regNumber shiftReg = op2->GetRegNum();
                if (shiftReg == REG_NA)
                {
                    MipsTraceNyi("genCodeForTreeNode::GT_LSH(variable-shift)");
                    break;
                }
                GetEmitter()->emitIns_R_R(INS_lsl, attr, dstReg, shiftReg);
            }

            genProduceReg(treeNode);
            break;
        }

        case GT_RSH:
        case GT_RSZ:
        {
            GenTreeOp* shiftNode = treeNode->AsOp();
            GenTree*   op1       = shiftNode->gtOp1;
            GenTree*   op2       = shiftNode->gtOp2;

            genConsumeRegs(op1);
            genConsumeRegs(op2);

            regNumber dstReg = treeNode->GetRegNum();
            if (dstReg == REG_NA)
            {
                dstReg = op1->GetRegNum();
                if (dstReg == REG_NA)
                {
                    dstReg = rsGetRsvdReg();
                }
            }

            emitAttr attr = emitActualTypeSize(treeNode->TypeGet());
            if (attr == EA_UNKNOWN)
            {
                attr = EA_PTRSIZE;
            }

            regNumber srcReg = op1->GetRegNum();
            if (dstReg != srcReg)
            {
                GetEmitter()->emitIns_Mov(INS_mov, attr, dstReg, srcReg, false);
            }

            instruction shiftIns = treeNode->OperIs(GT_RSH) ? INS_asr : INS_lsr;

            unsigned shiftAmount = 0;
            if (MipsTryGetShiftAmountFromConst(op2, &shiftAmount))
            {
                if (shiftAmount != 0)
                {
                    GetEmitter()->emitIns_AR_R(shiftIns, attr, dstReg, dstReg, static_cast<int>(shiftAmount));
                }
            }
            else
            {
                regNumber shiftReg = op2->GetRegNum();
                if (shiftReg == REG_NA)
                {
                    MipsTraceNyi("genCodeForTreeNode::GT_RSH/GT_RSZ(variable-shift)");
                    break;
                }
                GetEmitter()->emitIns_R_R(shiftIns, attr, dstReg, shiftReg);
            }

            genProduceReg(treeNode);
            break;
        }

        case GT_IND:
        {
            GenTreeIndir* indirNode = treeNode->AsIndir();
            GenTree*      addrNode  = indirNode->Addr();
            genConsumeRegs(addrNode);

            regNumber dstReg = treeNode->GetRegNum();
            assert(dstReg != REG_NA);

            regNumber baseReg = addrNode->GetRegNum();
            if (baseReg == REG_NA)
            {
                if (addrNode->isContainedIntOrIImmed())
                {
                    baseReg = rsGetRsvdReg();
                    instGen_Set_Reg_To_Imm(EA_PTRSIZE, baseReg, addrNode->AsIntConCommon()->IconValue(),
                                           INS_FLAGS_DONT_CARE DEBUGARG(0) DEBUGARG(addrNode->gtFlags));
                }
                else if (addrNode->OperIs(GT_LCL_ADDR))
                {
                    GenTreeLclFld* lclAddr = addrNode->AsLclFld();
                    baseReg                = rsGetRsvdReg();
                    GetEmitter()->emitIns_R_S(INS_lea, EA_PTRSIZE, baseReg, lclAddr->GetLclNum(), lclAddr->GetLclOffs());
                }
            }

            if (baseReg == REG_NA)
            {
                MipsTraceNyi("genCodeForTreeNode::GT_IND(baseReg)");
                break;
            }

            emitAttr attr = emitActualTypeSize(treeNode->TypeGet());
            if (attr == EA_UNKNOWN)
            {
                attr = EA_PTRSIZE;
            }

            GetEmitter()->emitIns_R_AR(ins_Load(treeNode->TypeGet()), attr, dstReg, baseReg, 0);
            genProduceReg(treeNode);
            break;
        }

        case GT_STOREIND:
        {
            GenTreeStoreInd* storeNode = treeNode->AsStoreInd();
            GenTree*         addrNode  = storeNode->Addr();
            GenTree*         dataNode  = storeNode->Data();

            GCInfo::WriteBarrierForm writeBarrierForm = gcInfo.gcIsWriteBarrierCandidate(storeNode);
            if (writeBarrierForm != GCInfo::WBF_NoBarrier)
            {
                genConsumeOperands(storeNode);

                noway_assert(dataNode->GetRegNum() != REG_WRITE_BARRIER_DST);

                genCopyRegIfNeeded(addrNode, REG_WRITE_BARRIER_DST);
                genCopyRegIfNeeded(dataNode, REG_WRITE_BARRIER_SRC);

                genGCWriteBarrier(storeNode, writeBarrierForm);
                genUpdateLife(storeNode);
                break;
            }

            genConsumeAddress(addrNode);
            if (!dataNode->isContained())
            {
                genConsumeRegs(dataNode);
            }

            regNumber baseReg = addrNode->GetRegNum();
            if (baseReg == REG_NA)
            {
                if (addrNode->isContainedIntOrIImmed())
                {
                    baseReg = rsGetRsvdReg();
                    instGen_Set_Reg_To_Imm(EA_PTRSIZE, baseReg, addrNode->AsIntConCommon()->IconValue(),
                                           INS_FLAGS_DONT_CARE DEBUGARG(0) DEBUGARG(addrNode->gtFlags));
                }
                else if (addrNode->OperIs(GT_LCL_ADDR))
                {
                    GenTreeLclFld* lclAddr = addrNode->AsLclFld();
                    baseReg                = rsGetRsvdReg();
                    GetEmitter()->emitIns_R_S(INS_lea, EA_PTRSIZE, baseReg, lclAddr->GetLclNum(), lclAddr->GetLclOffs());
                }
            }

            if (baseReg == REG_NA)
            {
                MipsTraceNyi("genCodeForTreeNode::GT_STOREIND(baseReg)");
                break;
            }

            regNumber dataReg = REG_NA;
            if (dataNode->isContainedIntOrIImmed())
            {
                if (dataNode->IsIntegralConst(0))
                {
                    dataReg = REG_R0;
                }
                else
                {
                    dataReg = rsGetRsvdReg();
                    instGen_Set_Reg_To_Imm(EA_PTRSIZE, dataReg, dataNode->AsIntConCommon()->IconValue(),
                                           INS_FLAGS_DONT_CARE DEBUGARG(0) DEBUGARG(dataNode->gtFlags));
                }
            }
            else
            {
                dataReg = dataNode->GetRegNum();
            }

            if (dataReg == REG_NA)
            {
                MipsTraceNyi("genCodeForTreeNode::GT_STOREIND(dataReg)");
                break;
            }

            var_types storeType = storeNode->TypeGet();
            emitAttr  attr      = emitActualTypeSize(storeType);
            if (attr == EA_UNKNOWN)
            {
                attr = EA_PTRSIZE;
            }

            GetEmitter()->emitIns_R_AR(ins_Store(storeType), attr, dataReg, baseReg, 0);
            genUpdateLife(storeNode);
            break;
        }

        case GT_CMP:
        {
            GenTreeOp* cmpNode = treeNode->AsOp();
            GenTree*   op1     = cmpNode->gtOp1;
            GenTree*   op2     = cmpNode->gtOp2;

            genConsumeRegs(op1);
            genConsumeRegs(op2);

            emitAttr attr = emitActualTypeSize(op1->TypeGet());
            if (attr == EA_UNKNOWN)
            {
                attr = EA_PTRSIZE;
            }

            if (op1->isContainedIntOrIImmed() && op2->isContainedIntOrIImmed())
            {
                ssize_t cmpValue = op1->AsIntConCommon()->IconValue() - op2->AsIntConCommon()->IconValue();
                instGen_Set_Reg_To_Imm(EA_4BYTE, REG_R1, cmpValue, INS_FLAGS_DONT_CARE DEBUGARG(0) DEBUGARG(GTF_EMPTY));
            }
            else
            {
                regNumber lhsReg = op1->GetRegNum();
                if (lhsReg == REG_NA)
                {
                    lhsReg = rsGetRsvdReg();
                    instGen_Set_Reg_To_Imm(attr, lhsReg, op1->AsIntConCommon()->IconValue(), INS_FLAGS_DONT_CARE
                                               DEBUGARG(0) DEBUGARG(op1->gtFlags));
                }

                if (op2->isContainedIntOrIImmed())
                {
                    GetEmitter()->emitIns_R_I(INS_cmp, attr, lhsReg, op2->AsIntConCommon()->IconValue());
                }
                else
                {
                    GetEmitter()->emitIns_R_R(INS_cmp, attr, lhsReg, op2->GetRegNum());
                }
            }
            break;
        }

        case GT_EQ:
        case GT_NE:
        {
            GenTreeOp* cmpNode = treeNode->AsOp();
            GenTree*   op1     = cmpNode->gtOp1;
            GenTree*   op2     = cmpNode->gtOp2;

            genConsumeRegs(op1);
            genConsumeRegs(op2);

            regNumber lhsReg = op1->GetRegNum();
            regNumber rhsReg = op2->GetRegNum();
            emitAttr  attr   = emitActualTypeSize(op1->TypeGet());
            if (attr == EA_UNKNOWN)
            {
                attr = EA_PTRSIZE;
            }

            if (lhsReg == REG_NA)
            {
                if (op1->isContainedIntOrIImmed())
                {
                    lhsReg = rsGetRsvdReg();
                    instGen_Set_Reg_To_Imm(attr, lhsReg, op1->AsIntConCommon()->IconValue(), INS_FLAGS_DONT_CARE
                                               DEBUGARG(0) DEBUGARG(op1->gtFlags));
                }
            }

            if (lhsReg == REG_NA)
            {
                MipsTraceNyi("genCodeForTreeNode::GT_EQ/GT_NE(lhs)");
                break;
            }

            if (op2->isContainedIntOrIImmed())
            {
                GetEmitter()->emitIns_R_I(INS_cmp, attr, lhsReg, op2->AsIntConCommon()->IconValue());
            }
            else
            {
                if (rhsReg == REG_NA)
                {
                    MipsTraceNyi("genCodeForTreeNode::GT_EQ/GT_NE(rhs)");
                    break;
                }
                GetEmitter()->emitIns_R_R(INS_cmp, attr, lhsReg, rhsReg);
            }

            regNumber dstReg = treeNode->GetRegNum();
            if (dstReg == REG_NA)
            {
                dstReg = rsGetRsvdReg();
            }

            instGen_Set_Reg_To_Imm(EA_4BYTE, dstReg, 0, INS_FLAGS_DONT_CARE DEBUGARG(0) DEBUGARG(GTF_EMPTY));

            instruction skipSetIns = treeNode->OperIs(GT_EQ) ? INS_bne : INS_beq;
            GetEmitter()->emitIns_J(skipSetIns, nullptr, 2);

            instGen_Set_Reg_To_Imm(EA_4BYTE, dstReg, 1, INS_FLAGS_DONT_CARE DEBUGARG(0) DEBUGARG(GTF_EMPTY));
            genProduceReg(treeNode);
            break;
        }

        case GT_BITCAST:
        {
            GenTree* op1 = treeNode->AsOp()->gtOp1;
            genConsumeRegs(op1);

            regNumber dstReg = treeNode->GetRegNum();
            if (dstReg == REG_NA)
            {
                MipsTraceNyi("genCodeForTreeNode::GT_BITCAST(dst)");
                break;
            }

            emitAttr attr = emitActualTypeSize(treeNode->TypeGet());
            if (attr == EA_UNKNOWN)
            {
                attr = EA_PTRSIZE;
            }

            if (op1->isContainedIntOrIImmed())
            {
                instGen_Set_Reg_To_Imm(attr, dstReg, op1->AsIntConCommon()->IconValue(), INS_FLAGS_DONT_CARE
                                           DEBUGARG(0) DEBUGARG(op1->gtFlags));
            }
            else
            {
                regNumber srcReg = op1->GetRegNum();
                if (srcReg == REG_NA && op1->OperIsLocal())
                {
                    emitAttr srcAttr = emitActualTypeSize(op1->TypeGet());
                    if (srcAttr == EA_UNKNOWN)
                    {
                        srcAttr = EA_PTRSIZE;
                    }
                    GetEmitter()->emitIns_R_S(ins_Load(op1->TypeGet()), srcAttr, dstReg, op1->AsLclVarCommon()->GetLclNum(),
                                              op1->AsLclVarCommon()->GetLclOffs());
                    genProduceReg(treeNode);
                    break;
                }

                if (srcReg == REG_NA && op1->OperIs(GT_IND))
                {
                    GenTreeIndir* indir = op1->AsIndir();
                    GenTree*      addr  = indir->Addr();
                    genConsumeAddress(addr);
                    regNumber baseReg = addr->GetRegNum();
                    if (baseReg == REG_NA && addr->isContainedIntOrIImmed())
                    {
                        baseReg = rsGetRsvdReg();
                        instGen_Set_Reg_To_Imm(EA_PTRSIZE, baseReg, addr->AsIntConCommon()->IconValue(),
                                               INS_FLAGS_DONT_CARE DEBUGARG(0) DEBUGARG(addr->gtFlags));
                    }

                    if (baseReg != REG_NA)
                    {
                        emitAttr srcAttr = emitActualTypeSize(op1->TypeGet());
                        if (srcAttr == EA_UNKNOWN)
                        {
                            srcAttr = EA_PTRSIZE;
                        }
                        GetEmitter()->emitIns_R_AR(ins_Load(op1->TypeGet()), srcAttr, dstReg, baseReg, 0);
                        genProduceReg(treeNode);
                        break;
                    }
                }

                if (srcReg == REG_NA)
                {
                    MipsTraceNyi("genCodeForTreeNode::GT_BITCAST(src)");
                    break;
                }

                if (dstReg != srcReg)
                {
                    GetEmitter()->emitIns_Mov(INS_mov, attr, dstReg, srcReg, false);
                }
            }

            genProduceReg(treeNode);
            break;
        }

        case GT_JCC:
            genCodeForJcc(treeNode->AsCC());
            break;

        case GT_LCLHEAP:
        {
            // Temporary bring-up strategy:
            // MIPS fallback backend does not yet have full localloc frame tracking/restoration.
            // Do not mutate SP here; instead place the scratch area sufficiently below current SP
            // so call frames are unlikely to clobber it.
            constexpr int kLocallocScratchGap = 4096;

            GenTree*   sizeNode = treeNode->AsOp()->gtOp1;
            regNumber  dstReg   = treeNode->GetRegNum();
            const auto attr     = EA_PTRSIZE;
            bool       isConstSize = sizeNode->isContainedIntOrIImmed();
            regNumber  sizeReg     = REG_NA;

            genConsumeRegs(sizeNode);

            assert(dstReg != REG_NA);
            if (!isConstSize)
            {
                sizeReg = sizeNode->GetRegNum();
                if (sizeReg == dstReg)
                {
                    regNumber tmpReg = rsGetRsvdReg();
                    GetEmitter()->emitIns_Mov(INS_mov, attr, tmpReg, sizeReg, false);
                    sizeReg = tmpReg;
                }
            }

            if (dstReg != REG_SPBASE)
            {
                GetEmitter()->emitIns_Mov(INS_mov, attr, dstReg, REG_SPBASE, false);
            }

            if (isConstSize)
            {
                ssize_t size = sizeNode->AsIntConCommon()->IconValue();
                if (size < 0)
                {
                    size = 0;
                }
                size = (size + (STACK_ALIGN - 1)) & ~static_cast<ssize_t>(STACK_ALIGN - 1);
                size += kLocallocScratchGap;
                if (size != 0)
                {
                    GetEmitter()->emitIns_AR_R(INS_lea, attr, dstReg, dstReg, static_cast<int>(-size));
                }
            }
            else
            {
                GetEmitter()->emitIns_R_R(INS_sub, attr, dstReg, sizeReg);
                if (kLocallocScratchGap != 0)
                {
                    GetEmitter()->emitIns_AR_R(INS_lea, attr, dstReg, dstReg, -kLocallocScratchGap);
                }
            }

            genProduceReg(treeNode);
            break;
        }

        case GT_INDEX_ADDR:
        {
            GenTreeIndexAddr* indexAddr = treeNode->AsIndexAddr();
            GenTree*          arrNode   = indexAddr->Arr();
            GenTree*          idxNode   = indexAddr->Index();

            genConsumeRegs(arrNode);
            genConsumeRegs(idxNode);

            regNumber dstReg = treeNode->GetRegNum();
            assert(dstReg != REG_NA);

            regNumber baseReg = arrNode->GetRegNum();
            if (baseReg == REG_NA)
            {
                MipsTraceNyi("genCodeForTreeNode::GT_INDEX_ADDR(base)");
                break;
            }

            if (dstReg != baseReg)
            {
                GetEmitter()->emitIns_Mov(INS_mov, EA_PTRSIZE, dstReg, baseReg, false);
            }

            if (indexAddr->gtElemOffset != 0)
            {
                GetEmitter()->emitIns_AR_R(INS_lea, EA_PTRSIZE, dstReg, dstReg, static_cast<int>(indexAddr->gtElemOffset));
            }

            unsigned elemShift = 0;
            bool     hasPow2   = MipsTryGetPowerOfTwoShift(static_cast<ssize_t>(indexAddr->gtElemSize), &elemShift);

            if (idxNode->isContainedIntOrIImmed())
            {
                ssize_t scaled = idxNode->AsIntConCommon()->IconValue() * static_cast<ssize_t>(indexAddr->gtElemSize);
                if (scaled != 0)
                {
                    GetEmitter()->emitIns_AR_R(INS_lea, EA_PTRSIZE, dstReg, dstReg, static_cast<int>(scaled));
                }
            }
            else if (hasPow2)
            {
                regNumber idxReg = idxNode->GetRegNum();
                regNumber tmpReg = idxReg;
                if (tmpReg == dstReg)
                {
                    tmpReg = rsGetRsvdReg();
                    GetEmitter()->emitIns_Mov(INS_mov, EA_PTRSIZE, tmpReg, idxReg, false);
                }

                if (elemShift != 0)
                {
                    GetEmitter()->emitIns_AR_R(INS_lsl, EA_PTRSIZE, tmpReg, tmpReg, static_cast<int>(elemShift));
                }

                GetEmitter()->emitIns_R_R(INS_add, EA_PTRSIZE, dstReg, tmpReg);
            }
            else
            {
                regNumber idxReg    = idxNode->GetRegNum();
                regNumber scaledReg = idxReg;
                if (scaledReg == dstReg)
                {
                    scaledReg = rsGetRsvdReg();
                    GetEmitter()->emitIns_Mov(INS_mov, EA_PTRSIZE, scaledReg, idxReg, false);
                }

                regNumber scaleReg = rsGetRsvdReg();
                if (scaleReg == scaledReg)
                {
                    scaleReg = REG_R1;
                }

                instGen_Set_Reg_To_Imm(EA_PTRSIZE, scaleReg, static_cast<ssize_t>(indexAddr->gtElemSize),
                                       INS_FLAGS_DONT_CARE DEBUGARG(0) DEBUGARG(indexAddr->gtFlags));
                GetEmitter()->emitIns_R_R(INS_mul, EA_PTRSIZE, scaledReg, scaleReg);
                GetEmitter()->emitIns_R_R(INS_add, EA_PTRSIZE, dstReg, scaledReg);
            }

            genProduceReg(treeNode);
            break;
        }

        case GT_STORE_BLK:
        {
            GenTreeBlk* blkNode  = treeNode->AsBlk();
            GenTree*    addrNode = blkNode->Addr();
            GenTree*    dataNode = blkNode->Data();
            bool isCopyBlk = blkNode->OperIsCopyBlkOp();

            auto pickScratchReg = [&](regNumber avoid1, regNumber avoid2 = REG_NA) -> regNumber {
                regNumber candidate = rsGetRsvdReg();
                if ((candidate == avoid1) || (candidate == avoid2))
                {
                    candidate = ((avoid1 != REG_R1) && (avoid2 != REG_R1)) ? REG_R1 : REG_R2;
                }
                return candidate;
            };

            auto materializeCopySrcAddr = [&](regNumber avoidReg) -> regNumber {
                regNumber srcReg = dataNode->GetRegNum();

                bool localNeedsAddress =
                    dataNode->OperIsLocal() && ((blkNode->Size() > TARGET_POINTER_SIZE) || varTypeIsStruct(dataNode->TypeGet()));

                if (localNeedsAddress)
                {
                    regNumber localAddrReg = pickScratchReg(avoidReg, srcReg);
                    GetEmitter()->emitIns_R_S(INS_lea, EA_PTRSIZE, localAddrReg,
                                              dataNode->AsLclVarCommon()->GetLclNum(),
                                              dataNode->AsLclVarCommon()->GetLclOffs());
                    return localAddrReg;
                }

                if ((srcReg != REG_NA) && (srcReg != avoidReg))
                {
                    return srcReg;
                }

                regNumber materializedReg = pickScratchReg(avoidReg, srcReg);

                if (dataNode->isContainedIntOrIImmed())
                {
                    instGen_Set_Reg_To_Imm(EA_PTRSIZE, materializedReg, dataNode->AsIntConCommon()->IconValue(),
                                           INS_FLAGS_DONT_CARE DEBUGARG(0) DEBUGARG(dataNode->gtFlags));
                    return materializedReg;
                }

                if (dataNode->OperIs(GT_LCL_ADDR))
                {
                    GenTreeLclFld* lclAddr = dataNode->AsLclFld();
                    GetEmitter()->emitIns_R_S(INS_lea, EA_PTRSIZE, materializedReg, lclAddr->GetLclNum(),
                                              lclAddr->GetLclOffs());
                    return materializedReg;
                }

                if (dataNode->OperIsLocal())
                {
                    GetEmitter()->emitIns_R_S(ins_Load(TYP_I_IMPL), EA_PTRSIZE, materializedReg,
                                              dataNode->AsLclVarCommon()->GetLclNum(),
                                              dataNode->AsLclVarCommon()->GetLclOffs());
                    return materializedReg;
                }

                if (srcReg != REG_NA)
                {
                    GetEmitter()->emitIns_Mov(INS_mov, EA_PTRSIZE, materializedReg, srcReg, false);
                    return materializedReg;
                }

                return REG_NA;
            };

            genConsumeAddress(addrNode);
            if (isCopyBlk)
            {
                genConsumeAddress(dataNode);
            }
            else if (!dataNode->isContained())
            {
                genConsumeRegs(dataNode);
            }

            regNumber addrReg = addrNode->GetRegNum();
            if (addrReg == REG_NA)
            {
                regNumber copySrcHintReg = isCopyBlk ? dataNode->GetRegNum() : REG_NA;
                if (addrNode->isContainedIntOrIImmed())
                {
                    addrReg = pickScratchReg(copySrcHintReg);
                    instGen_Set_Reg_To_Imm(EA_PTRSIZE, addrReg, addrNode->AsIntConCommon()->IconValue(),
                                           INS_FLAGS_DONT_CARE DEBUGARG(0) DEBUGARG(addrNode->gtFlags));
                }
                else if (addrNode->OperIs(GT_LCL_ADDR))
                {
                    GenTreeLclFld* lclAddr = addrNode->AsLclFld();
                    addrReg                = pickScratchReg(copySrcHintReg);
                    GetEmitter()->emitIns_R_S(INS_lea, EA_PTRSIZE, addrReg, lclAddr->GetLclNum(), lclAddr->GetLclOffs());
                }
                else
                {
                    MipsTraceNyi("genCodeForTreeNode::GT_STORE_BLK(addr)");
                    break;
                }
            }

            unsigned size = blkNode->Size();
            if (size == 0)
            {
                break;
            }

            if (isCopyBlk)
            {
                if (size <= TARGET_POINTER_SIZE)
                {
                    regNumber dataReg = REG_NA;
                    if (dataNode->isContainedIntOrIImmed())
                    {
                        if (dataNode->IsIntegralConst(0))
                        {
                            dataReg = REG_R0;
                        }
                        else
                        {
                            dataReg = pickScratchReg(addrReg);
                            instGen_Set_Reg_To_Imm(EA_PTRSIZE, dataReg, dataNode->AsIntConCommon()->IconValue(),
                                                   INS_FLAGS_DONT_CARE DEBUGARG(0) DEBUGARG(dataNode->gtFlags));
                        }
                    }
                    else
                    {
                        dataReg = dataNode->GetRegNum();
                        if ((dataReg == REG_NA) && dataNode->OperIsLocal())
                        {
                            dataReg = pickScratchReg(addrReg);
                            GetEmitter()->emitIns_R_S(ins_Load(TYP_I_IMPL), EA_PTRSIZE, dataReg,
                                                      dataNode->AsLclVarCommon()->GetLclNum(),
                                                      dataNode->AsLclVarCommon()->GetLclOffs());
                        }
                    }

                    if (dataReg == REG_NA)
                    {
                        MipsTraceNyi("genCodeForTreeNode::GT_STORE_BLK(copy-small)");
                        break;
                    }

                    if (size == 1)
                    {
                        GetEmitter()->emitIns_R_AR(INS_strb, EA_1BYTE, dataReg, addrReg, 0);
                    }
                    else if (size == 2)
                    {
                        GetEmitter()->emitIns_R_AR(INS_strh, EA_2BYTE, dataReg, addrReg, 0);
                    }
                    else
                    {
                        GetEmitter()->emitIns_R_AR(INS_str, EA_4BYTE, dataReg, addrReg, 0);
                    }
                }
                else
                {
                    regNumber srcReg = materializeCopySrcAddr(addrReg);
                    if (srcReg == REG_NA)
                    {
                        MipsTraceNyi("genCodeForTreeNode::GT_STORE_BLK(src)");
                        break;
                    }

                    regNumber tmpReg = pickScratchReg(addrReg, srcReg);
                    for (unsigned offset = 0; offset < size; offset++)
                    {
                        GetEmitter()->emitIns_R_AR(INS_ldrb, EA_1BYTE, tmpReg, srcReg, static_cast<int>(offset));
                        GetEmitter()->emitIns_R_AR(INS_strb, EA_1BYTE, tmpReg, addrReg, static_cast<int>(offset));
                    }
                }
            }
            else
            {
                regNumber initReg = REG_NA;
                if (dataNode->isContainedIntOrIImmed())
                {
                    if (dataNode->IsIntegralConst(0))
                    {
                        initReg = REG_R0;
                    }
                    else
                    {
                        initReg = rsGetRsvdReg();
                        instGen_Set_Reg_To_Imm(EA_PTRSIZE, initReg, dataNode->AsIntConCommon()->IconValue(),
                                               INS_FLAGS_DONT_CARE DEBUGARG(0) DEBUGARG(dataNode->gtFlags));
                    }
                }
                else
                {
                    initReg = dataNode->GetRegNum();
                }

                if (initReg == REG_NA)
                {
                    MipsTraceNyi("genCodeForTreeNode::GT_STORE_BLK(init)");
                    break;
                }

                for (unsigned offset = 0; offset < size; offset++)
                {
                    GetEmitter()->emitIns_R_AR(INS_strb, EA_1BYTE, initReg, addrReg, static_cast<int>(offset));
                }
            }

            genUpdateLife(treeNode);
            break;
        }

        case GT_RETURN:
        case GT_RETFILT:
            genReturn(treeNode);
            break;

        case GT_LEA:
        {
            GenTreeAddrMode* lea     = treeNode->AsAddrMode();
            GenTree*         base    = lea->Base();
            GenTree*         index   = lea->Index();
            target_ssize_t   offset  = lea->Offset();
            regNumber        destReg = lea->GetRegNum();
            unsigned         scale   = lea->GetScale();
            if (scale == 0)
            {
                scale = 1;
            }

            regNumber baseReg = REG_R0;
            if (base != nullptr)
            {
                baseReg = genConsumeReg(base);
            }

            regNumber indexReg = REG_NA;
            if (index != nullptr)
            {
                indexReg = genConsumeReg(index);
            }

            // Full addressing mode: base + index * scale + offset
            if ((base != nullptr) && (index != nullptr))
            {
                if (destReg != baseReg)
                {
                    GetEmitter()->emitIns_Mov(INS_mov, EA_PTRSIZE, destReg, baseReg, false);
                }

                regNumber scaledIndexReg = indexReg;
                unsigned  shiftAmount    = 0;

                if (scale == 1)
                {
                    // no-op
                }
                else if (MipsTryGetPowerOfTwoShift(static_cast<ssize_t>(scale), &shiftAmount))
                {
                    if (scaledIndexReg == destReg)
                    {
                        scaledIndexReg = rsGetRsvdReg();
                        GetEmitter()->emitIns_Mov(INS_mov, EA_PTRSIZE, scaledIndexReg, indexReg, false);
                    }

                    if (shiftAmount != 0)
                    {
                        GetEmitter()->emitIns_AR_R(INS_lsl, EA_PTRSIZE, scaledIndexReg, scaledIndexReg,
                                                   static_cast<int>(shiftAmount));
                    }
                }
                else if (scale > 1 && scale <= 8)
                {
                    regNumber accumReg = rsGetRsvdReg();
                    GetEmitter()->emitIns_Mov(INS_mov, EA_PTRSIZE, accumReg, indexReg, false);
                    for (unsigned i = 1; i < scale; i++)
                    {
                        GetEmitter()->emitIns_R_R(INS_add, EA_PTRSIZE, accumReg, indexReg);
                    }
                    scaledIndexReg = accumReg;
                }
                else
                {
                    MipsTraceNyi("genCodeForTreeNode::GT_LEA(scale)");
                }

                GetEmitter()->emitIns_R_R(INS_add, EA_PTRSIZE, destReg, scaledIndexReg);

                if (offset != 0)
                {
                    GetEmitter()->emitIns_AR_R(INS_lea, EA_PTRSIZE, destReg, destReg, static_cast<int>(offset));
                }

                genProduceReg(treeNode);
                break;
            }

            // index * scale + offset
            if ((base == nullptr) && (index != nullptr))
            {
                if (destReg != indexReg)
                {
                    GetEmitter()->emitIns_Mov(INS_mov, EA_PTRSIZE, destReg, indexReg, false);
                }

                unsigned shiftAmount = 0;
                if (scale == 1)
                {
                    // no-op
                }
                else if (MipsTryGetPowerOfTwoShift(static_cast<ssize_t>(scale), &shiftAmount))
                {
                    if (shiftAmount != 0)
                    {
                        GetEmitter()->emitIns_AR_R(INS_lsl, EA_PTRSIZE, destReg, destReg,
                                                   static_cast<int>(shiftAmount));
                    }
                }
                else if (scale > 1 && scale <= 8)
                {
                    regNumber originalReg = rsGetRsvdReg();
                    GetEmitter()->emitIns_Mov(INS_mov, EA_PTRSIZE, originalReg, destReg, false);
                    for (unsigned i = 1; i < scale; i++)
                    {
                        GetEmitter()->emitIns_R_R(INS_add, EA_PTRSIZE, destReg, originalReg);
                    }
                }
                else
                {
                    MipsTraceNyi("genCodeForTreeNode::GT_LEA(index-scale)");
                }

                if (offset != 0)
                {
                    GetEmitter()->emitIns_AR_R(INS_lea, EA_PTRSIZE, destReg, destReg, static_cast<int>(offset));
                }

                genProduceReg(treeNode);
                break;
            }

            if (base == nullptr && index == nullptr)
            {
                instGen_Set_Reg_To_Imm(EA_PTRSIZE, destReg, offset, INS_FLAGS_DONT_CARE DEBUGARG(0)
                                           DEBUGARG(GTF_EMPTY));
            }
            else
            {
                GetEmitter()->emitIns_AR_R(INS_lea, EA_PTRSIZE, destReg, baseReg, (int)offset);
            }

            genProduceReg(treeNode);
            break;
        }

        case GT_IL_OFFSET:
        case GT_NOP:
            break;

        default:
            if (MipsTraceCodegenNodes() && MipsTraceMethodEnabled(compiler))
            {
                std::fprintf(stderr, "MIPS-CODEGEN-NYI method=%s op=%u(%s)\n", MipsCurrentMethodName(compiler),
                             static_cast<unsigned>(treeNode->OperGet()), MipsOpName(treeNode->OperGet()));
                std::fflush(stderr);
            }
            break;
    }
}

void CodeGen::genFloatToFloatCast(GenTree* treeNode)
{
    (void)treeNode;
    MipsTraceNyi(__func__);
}

void CodeGen::genEmitGSCookieCheck(bool tailCall)
{
    (void)tailCall;
    if (std::getenv("DOTNET_MIPS_TRACE_CODEGEN_NODES") != nullptr)
    {
        std::fprintf(stderr, "MIPS-CODEGEN-NOOP %s\n", __func__);
        std::fflush(stderr);
    }
}

void CodeGen::genSetGSSecurityCookie(regNumber initReg, bool* pInitRegZeroed)
{
    (void)initReg;
    (void)pInitRegZeroed;
    if (std::getenv("DOTNET_MIPS_TRACE_CODEGEN_NODES") != nullptr)
    {
        std::fprintf(stderr, "MIPS-CODEGEN-NOOP %s\n", __func__);
        std::fflush(stderr);
    }
}

void CodeGen::instGen_Set_Reg_To_Imm(emitAttr  size,
                                     regNumber reg,
                                     ssize_t   imm,
                                     insFlags  flags DEBUGARG(size_t targetHandle) DEBUGARG(GenTreeFlags gtFlags))
{
    if (!compiler->opts.compReloc)
    {
        size = EA_SIZE(size);
    }

    emitAttr actualSize = EA_SIZE(size);
    if (actualSize == EA_UNKNOWN)
    {
        actualSize = EA_PTRSIZE;
    }

    if (EA_IS_CNS_RELOC(size))
    {
        // Materialize relocatable pointer constants via an inline literal.
        // Sequence:
        //   bl  +2
        //   nop
        //   .word <reloc target>
        //   lw  reg, 0(ra)
        //   lw  ra,  0(sp)   ; restore function return address
        GetEmitter()->emitIns_I(INS_bl, EA_4BYTE, 2);
        GetEmitter()->emitIns(INS_nop);

        emitAttr literalAttr = EA_SET_FLG(EA_4BYTE, EA_CNS_RELOC_FLG);
        GetEmitter()->emitIns_I(INS_bkpt, literalAttr, (target_ssize_t)imm);

        GetEmitter()->emitIns_R_AR(INS_ldr, actualSize, reg, REG_RA, 0);
        GetEmitter()->emitIns_R_AR(INS_ldr, EA_PTRSIZE, REG_RA, REG_SPBASE, 0);

        regSet.verifyRegUsed(reg);

#ifdef DEBUG
        (void)targetHandle;
        (void)gtFlags;
#endif
        return;
    }

    if (MipsFitsSigned16(imm))
    {
        GetEmitter()->emitIns_R_I(INS_mov, actualSize, reg, (target_ssize_t)imm, flags DEBUGARG(gtFlags));
    }
    else
    {
        int32_t value = (int32_t)imm;
        int32_t hi    = (value + 0x8000) >> 16;
        int32_t lo    = value - (hi << 16);

        GetEmitter()->emitIns_R_I(INS_movw, actualSize, reg, (target_ssize_t)hi, flags DEBUGARG(gtFlags));
        if (lo != 0)
        {
            GetEmitter()->emitIns_AR_R(INS_lea, actualSize, reg, reg, lo);
        }
    }

    regSet.verifyRegUsed(reg);

#ifdef DEBUG
    (void)targetHandle;
    (void)gtFlags;
#endif
    if (MipsTraceCodegenNodes())
    {
        std::fprintf(stderr, "MIPS-CODEGEN-IMM %s size=%u reg=%d imm=%zd\n", __func__, static_cast<unsigned>(size),
                     static_cast<int>(reg), imm);
        std::fflush(stderr);
    }
}

void CodeGen::genSetRegToConst(regNumber targetReg, var_types targetType, GenTree* tree)
{
    if (!tree->OperIs(GT_CNS_INT))
    {
        MipsTraceNyi(__func__);
        return;
    }

    GenTreeIntCon* con    = tree->AsIntCon();
    ssize_t        cnsVal = con->IconValue();

    emitAttr attr = emitActualTypeSize(targetType);
    if (con->ImmedValNeedsReloc(compiler))
    {
        attr = EA_SET_FLG(attr, EA_CNS_RELOC_FLG);
    }
    if (targetType == TYP_BYREF)
    {
        attr = EA_SET_FLG(attr, EA_BYREF_FLG);
    }

    instGen_Set_Reg_To_Imm(attr, targetReg, cnsVal,
                           INS_FLAGS_DONT_CARE DEBUGARG(con->gtTargetHandle) DEBUGARG(con->gtFlags));
}

void CodeGen::genCodeForLclAddr(GenTreeLclFld* lclAddrNode)
{
    regNumber targetReg = lclAddrNode->GetRegNum();
    assert(targetReg != REG_NA);

    GetEmitter()->emitIns_R_S(INS_lea, EA_PTRSIZE, targetReg, lclAddrNode->GetLclNum(), lclAddrNode->GetLclOffs());
    genProduceReg(lclAddrNode);
}

void CodeGen::genCodeForLclFld(GenTreeLclFld* tree)
{
    regNumber targetReg = tree->GetRegNum();
    assert(targetReg != REG_NA);

    var_types loadType = tree->TypeGet();
    emitAttr  attr     = emitActualTypeSize(loadType);
    GetEmitter()->emitIns_R_S(ins_Load(loadType), attr, targetReg, tree->GetLclNum(), tree->GetLclOffs());
    genProduceReg(tree);
}

void CodeGen::genCodeForLclVar(GenTreeLclVar* tree)
{
    regNumber targetReg = tree->GetRegNum();
    assert(targetReg != REG_NA);

    LclVarDsc* varDsc   = compiler->lvaGetDesc(tree);
    var_types  loadType = varDsc->GetRegisterType(tree);
    emitAttr   attr     = emitActualTypeSize(loadType);

    GetEmitter()->emitIns_R_S(ins_Load(loadType), attr, targetReg, tree->GetLclNum(), 0);
    genProduceReg(tree);
}

void CodeGen::genCodeForStoreLclVar(GenTreeLclVar* lclNode)
{
    GenTree*   data      = lclNode->gtOp1;
    LclVarDsc* varDsc    = compiler->lvaGetDesc(lclNode);
    regNumber  targetReg = lclNode->GetRegNum();
    unsigned   varNum    = lclNode->GetLclNum();
    var_types  dstType   = varDsc->GetRegisterType(lclNode);

    genConsumeRegs(data);

    regNumber dataReg = REG_NA;
    if (data->isContainedIntOrIImmed())
    {
        if (data->IsIntegralConst(0))
        {
            dataReg = REG_R0;
        }
        else
        {
            dataReg = (targetReg == REG_NA) ? rsGetRsvdReg() : targetReg;
            instGen_Set_Reg_To_Imm(emitActualTypeSize(dstType), dataReg, data->AsIntConCommon()->IconValue(),
                                   INS_FLAGS_DONT_CARE DEBUGARG(0) DEBUGARG(GTF_EMPTY));
        }
    }
    else
    {
        dataReg = data->GetRegNum();
    }

    assert(dataReg != REG_NA);

    if (targetReg == REG_NA)
    {
        inst_set_SV_var(lclNode);
        GetEmitter()->emitIns_S_R(ins_Store(dstType), emitActualTypeSize(dstType), dataReg, varNum, 0);
        genUpdateLife(lclNode);
        varDsc->SetRegNum(REG_STK);
    }
    else
    {
        inst_Mov(dstType, targetReg, dataReg, true);
        genProduceReg(lclNode);
    }
}

void CodeGen::genPutArgReg(GenTreeOp* tree)
{
    assert(tree->OperIs(GT_PUTARG_REG));

    var_types targetType = tree->TypeGet();
    regNumber targetReg  = tree->GetRegNum();
    GenTree*  op1        = tree->gtOp1;

    genConsumeReg(op1);

    if (varTypeIsFloating(tree) && emitter::isGeneralRegister(targetReg))
    {
        targetType = emitActualTypeSize(targetType) == EA_4BYTE ? TYP_INT : TYP_LONG;
    }

    GetEmitter()->emitIns_Mov(ins_Copy(op1->GetRegNum(), targetType), emitActualTypeSize(targetType), targetReg,
                              op1->GetRegNum(), true);
    genProduceReg(tree);
}

void CodeGen::genPutArgStk(GenTreePutArgStk* treeNode)
{
    GenTree* data = treeNode->Data();
    genConsumeRegs(data);

    unsigned varNumOut = compiler->lvaOutgoingArgSpaceVar;
    unsigned argOffset = treeNode->getArgOffset();

    if (MipsTraceCodegenNodes() && MipsTraceMethodEnabled(compiler))
    {
        const char* methodName = compiler->eeGetMethodFullName(compiler->info.compMethodHnd);
        std::fprintf(stderr,
                     "MIPS-PUTARG-STK method=%s offset=%u stackBytes=%u dataType=%d dataOper=%d contained=%d\n",
                     methodName != nullptr ? methodName : "<null>",
                     argOffset,
                     treeNode->GetStackByteSize(),
                     (int)data->TypeGet(),
                     (int)data->OperGet(),
                     data->isContained() ? 1 : 0);
        std::fflush(stderr);
    }

    regNumber dataReg = REG_NA;
    if (data->isContainedIntOrIImmed())
    {
        if (data->IsIntegralConst(0))
        {
            dataReg = REG_R0;
        }
        else
        {
            dataReg = rsGetRsvdReg();
            instGen_Set_Reg_To_Imm(EA_PTRSIZE, dataReg, data->AsIntConCommon()->IconValue(), INS_FLAGS_DONT_CARE
                                       DEBUGARG(0) DEBUGARG(GTF_EMPTY));
        }
    }
    else
    {
        dataReg = data->GetRegNum();
    }

    assert(dataReg != REG_NA);
    var_types dataType = genActualType(data);
    GetEmitter()->emitIns_S_R(ins_Store(dataType), emitActualTypeSize(dataType), dataReg, varNumOut, argOffset);
}

void CodeGen::genCallInstruction(GenTreeCall* call)
{
    EmitCallParams params;
    params.isJump      = call->IsFastTailCall();
    params.hasAsyncRet = call->IsAsync();

    if (!call->IsUnusedValue())
    {
        if (call->TypeIs(TYP_REF))
        {
            params.retSize = EA_GCREF;
        }
        else if (call->TypeIs(TYP_BYREF))
        {
            params.retSize = EA_BYREF;
        }
    }

    CORINFO_METHOD_HANDLE methodHandle = nullptr;
    GenTree*              target       = getCallTarget(call, &methodHandle);

    if (MipsTraceCodegenNodes())
    {
        const char* curMethodName = compiler->eeGetMethodFullName(compiler->info.compMethodHnd);
        const char* callMethodName =
            (methodHandle != nullptr) ? compiler->eeGetMethodFullName(methodHandle) : "<null-method>";
        std::fprintf(stderr,
                     "MIPS-CALL method=%s callType=%d helper=%d target=%p callMeth=%s direct=0x%zx\n",
                     curMethodName != nullptr ? curMethodName : "<null>", (int)call->gtCallType,
                     call->IsHelperCall() ? 1 : 0, (void*)target, callMethodName != nullptr ? callMethodName : "<null>",
                     (size_t)call->gtDirectCallAddress);
        if ((target != nullptr) && target->OperIs(GT_CNS_INT))
        {
            GenTreeIntCon* icon = target->AsIntCon();
            std::fprintf(stderr,
                         "MIPS-CALL-TARGET-ICON val=0x%zx flags=0x%08x handle=0x%08x reloc=%d\n",
                         (size_t)icon->IconValue(), (unsigned)icon->gtFlags, (unsigned)icon->GetIconHandleFlag(),
                         icon->ImmedValNeedsReloc(compiler) ? 1 : 0);
        }
        std::fflush(stderr);
    }

    regNumber targetReg = REG_NA;
    if (target != nullptr)
    {
        if (target->OperIs(GT_CNS_INT))
        {
            GenTreeIntCon* icon = target->AsIntCon();
            if (icon->ImmedValNeedsReloc(compiler))
            {
                params.callType = EC_FUNC_TOKEN;
                params.addr     = (void*)icon->IconValue();
                params.methHnd  = methodHandle;
                if (MipsTraceCodegenNodes())
                {
                    std::fprintf(stderr, "MIPS-CALL-USE-FUNC-TOKEN addr=0x%zx\n", (size_t)icon->IconValue());
                    std::fflush(stderr);
                }
                genEmitCallWithCurrentGC(params);
                return;
            }
        }

        if (!target->isContainedIntOrIImmed())
        {
            targetReg = genConsumeReg(target);
        }
        else
        {
            GenTreeIntCon* icon = target->AsIntCon();
            targetReg           = internalRegisters.GetSingle(call);
            if (targetReg == REG_NA)
            {
                targetReg = rsGetRsvdReg();
            }
            instGen_Set_Reg_To_Imm(EA_PTRSIZE, targetReg, icon->IconValue(), INS_FLAGS_DONT_CARE DEBUGARG(0)
                                       DEBUGARG(target->gtFlags));
        }
    }
    else
    {
        ssize_t targetAddr = 0;
        if (call->IsHelperCall())
        {
            CorInfoHelpFunc helperNum = compiler->eeGetHelperNum(methodHandle);
            if (helperNum != CORINFO_HELP_UNDEF)
            {
                CORINFO_CONST_LOOKUP helperLookup = compiler->compGetHelperFtn(helperNum);
                targetAddr                        = (ssize_t)helperLookup.addr;
                if (MipsTraceCodegenNodes())
                {
                    std::fprintf(stderr, "MIPS-CALL-HELPER helper=%u addr=0x%zx accessType=%d\n",
                                 (unsigned)helperNum, (size_t)helperLookup.addr, (int)helperLookup.accessType);
                    std::fflush(stderr);
                }
            }
        }
        else
        {
            targetAddr = (ssize_t)call->gtDirectCallAddress;
        }

        targetReg = internalRegisters.GetSingle(call);
        if (targetReg == REG_NA)
        {
            targetReg = rsGetRsvdReg();
        }

        instGen_Set_Reg_To_Imm(EA_PTRSIZE, targetReg, targetAddr,
                               INS_FLAGS_DONT_CARE DEBUGARG((size_t)methodHandle) DEBUGARG(GTF_EMPTY));
    }

    if (targetReg != REG_T9)
    {
        GetEmitter()->emitIns_Mov(INS_mov, EA_PTRSIZE, REG_T9, targetReg, false);
        targetReg = REG_T9;
    }

    params.callType = EC_INDIR_R;
    params.ireg     = targetReg;
    params.methHnd  = methodHandle;

    genEmitCallWithCurrentGC(params);
}

void CodeGen::genCall(GenTreeCall* call)
{
    genCallPlaceRegArgs(call);

    if (call->NeedsNullCheck())
    {
        const regNumber regThis = genGetThisArgReg(call);
        GetEmitter()->emitIns_R_AR(INS_ldr, EA_4BYTE, REG_R0, regThis, 0);
    }

    if (compiler->killGCRefs(call))
    {
        genDefineTempLabel(genCreateTempLabel());
    }

    genCallInstruction(call);
    // MIPS has a delay slot for jalr. Keep call semantics by always
    // occupying it with an explicit nop.
    GetEmitter()->emitIns(INS_nop);
    genDefinePendingCallLabel(call);

    var_types returnType = call->TypeGet();
    if (returnType != TYP_VOID)
    {
        regNumber returnReg = varTypeUsesFloatArgReg(returnType) ? REG_FLOATRET : REG_INTRET;
        if (call->GetRegNum() != returnReg)
        {
            inst_Mov(returnType, call->GetRegNum(), returnReg, false);
        }
        genProduceReg(call);
    }

    if ((call->gtNext == nullptr) && !compiler->opts.MinOpts() && !compiler->opts.compDbgCode)
    {
        gcInfo.gcMarkRegSetNpt(RBM_INTRET);
    }
}

#ifdef JIT32_GCENCODER
void* CodeGen::genCreateAndStoreGCInfo(unsigned codeSize, unsigned prologSize, unsigned epilogSize DEBUGARG(void* codePtr))
{
    (void)codeSize;
    (void)prologSize;
    (void)epilogSize;
#ifdef DEBUG
    (void)codePtr;
#endif
    if (std::getenv("DOTNET_MIPS_TRACE_CODEGEN_NODES") != nullptr)
    {
        std::fprintf(stderr, "MIPS-CODEGEN-NOOP %s codeSize=%u\n", __func__, codeSize);
        std::fflush(stderr);
    }
    return nullptr;
}
#else
void CodeGen::genCreateAndStoreGCInfo(unsigned codeSize, unsigned prologSize, unsigned epilogSize DEBUGARG(void* codePtr))
{
    (void)codeSize;
    (void)prologSize;
    (void)epilogSize;
#ifdef DEBUG
    (void)codePtr;
#endif
    if (std::getenv("DOTNET_MIPS_TRACE_CODEGEN_NODES") != nullptr)
    {
        std::fprintf(stderr, "MIPS-CODEGEN-NOOP %s codeSize=%u\n", __func__, codeSize);
        std::fflush(stderr);
    }
}
#endif

void CodeGen::genProfilingEnterCallback(regNumber initReg, bool* pInitRegZeroed)
{
    (void)initReg;
    (void)pInitRegZeroed;
    if (std::getenv("DOTNET_MIPS_TRACE_CODEGEN_NODES") != nullptr)
    {
        std::fprintf(stderr, "MIPS-CODEGEN-NOOP %s\n", __func__);
        std::fflush(stderr);
    }
}

void CodeGen::genProfilingLeaveCallback(unsigned helper)
{
    (void)helper;
    if (std::getenv("DOTNET_MIPS_TRACE_CODEGEN_NODES") != nullptr)
    {
        std::fprintf(stderr, "MIPS-CODEGEN-NOOP %s helper=%u\n", __func__, helper);
        std::fflush(stderr);
    }
}

void CodeGen::genPushCalleeSavedRegisters()
{
    if (std::getenv("DOTNET_MIPS_TRACE_CODEGEN_NODES") != nullptr)
    {
        std::fprintf(stderr, "MIPS-CODEGEN-NOOP %s\n", __func__);
        std::fflush(stderr);
    }
}

void CodeGen::genZeroInitFrameUsingBlockInit(int untrLclHi, int untrLclLo, regNumber initReg, bool* pInitRegZeroed)
{
    (void)untrLclHi;
    (void)untrLclLo;
    (void)initReg;
    (void)pInitRegZeroed;
    if (std::getenv("DOTNET_MIPS_TRACE_CODEGEN_NODES") != nullptr)
    {
        std::fprintf(stderr, "MIPS-CODEGEN-NOOP %s hi=%d lo=%d\n", __func__, untrLclHi, untrLclLo);
        std::fflush(stderr);
    }
}

void CodeGen::genCaptureFuncletPrologEpilogInfo()
{
    if (std::getenv("DOTNET_MIPS_TRACE_CODEGEN_NODES") != nullptr)
    {
        std::fprintf(stderr, "MIPS-CODEGEN-NOOP %s\n", __func__);
        std::fflush(stderr);
    }
}

void CodeGen::inst_JMP(emitJumpKind jmp, BasicBlock* tgtBlock)
{
    GetEmitter()->emitIns_J(emitter::emitJumpKindToIns(jmp), tgtBlock);
}

void emitter::emitIns_Mov(
    instruction ins, emitAttr attr, regNumber dstReg, regNumber srcReg, bool canSkip, insFlags flags)
{
    if (canSkip && (dstReg == srcReg))
    {
        return;
    }

    instrDesc* id = emitNewInstrSmall(attr);
    id->idIns(ins);
    id->idInsFmt(IF_T2_A);
    id->idInsSize(ISZ_32BIT);
    id->idReg1(dstReg);
    id->idReg2(srcReg);
    id->idSmallCns(0);
    dispIns(id);
    appendToCurIG(id);

    (void)flags;
    if (MipsTraceCodegenNodes())
    {
        std::fprintf(stderr, "MIPS-EMIT-NOOP %s ins=%u attr=%u dst=%d src=%d\n", __func__, static_cast<unsigned>(ins),
                     static_cast<unsigned>(attr), static_cast<int>(dstReg), static_cast<int>(srcReg));
        std::fflush(stderr);
    }
}

void emitter::emitIns_R_I(instruction    ins,
                          emitAttr       attr,
                          regNumber      reg,
                          target_ssize_t imm,
                          insFlags       flags DEBUGARG(GenTreeFlags gtFlags))
{
    instrDesc* id = emitNewInstrCns(attr, (cnsval_ssize_t)imm);
    id->idSetRelocFlags(attr);
    id->idIns(ins);
    id->idInsFmt(IF_T2_A);
    id->idInsSize(ISZ_32BIT);
    id->idReg1(reg);
    id->idReg2(REG_NA);
    dispIns(id);
    appendToCurIG(id);

    (void)imm;
    (void)flags;
#ifdef DEBUG
    (void)gtFlags;
#endif
    if (MipsTraceCodegenNodes())
    {
        std::fprintf(stderr, "MIPS-EMIT-NOOP %s ins=%u attr=%u reg=%d imm=%zd\n", __func__,
                     static_cast<unsigned>(ins), static_cast<unsigned>(attr), static_cast<int>(reg),
                     static_cast<ssize_t>(imm));
        std::fflush(stderr);
    }
}

void emitter::emitIns_R_R(instruction ins, emitAttr attr, regNumber reg1, regNumber reg2, insFlags flags)
{
    instrDesc* id = emitNewInstrSmall(attr);
    id->idIns(ins);
    id->idInsFmt(IF_T2_A);
    id->idInsSize(ISZ_32BIT);
    id->idReg1(reg1);
    id->idReg2(reg2);
    id->idSmallCns(0);
    dispIns(id);
    appendToCurIG(id);

    (void)flags;
    if (MipsTraceCodegenNodes())
    {
        std::fprintf(stderr, "MIPS-EMIT-NOOP %s ins=%u attr=%u reg1=%d reg2=%d\n", __func__,
                     static_cast<unsigned>(ins), static_cast<unsigned>(attr), static_cast<int>(reg1),
                     static_cast<int>(reg2));
        std::fflush(stderr);
    }
}

void emitter::emitIns_R_S(instruction ins, emitAttr attr, regNumber ireg, int varx, int offs, regNumber* pBaseReg)
{
    bool fpBased = false;
    int  base    = emitComp->lvaFrameAddress(varx, &fpBased);
    (void)fpBased;
    const target_ssize_t frameAndOutgoing =
        (target_ssize_t)emitComp->compLclFrameSize + (target_ssize_t)emitComp->lvaOutgoingArgSpaceSize;

    target_ssize_t disp = (target_ssize_t)base + offs;
    if (fpBased && (frameAndOutgoing > 0))
    {
        disp += frameAndOutgoing;
    }
    if (disp < 0)
    {
        // JIT stack temps can surface as negative stack displacements.
        // Materialize them in-frame so helper calls don't clobber them.
        disp = -disp - 8;
    }
    // Keep local-var accesses above the saved RA slot at 0(sp).
    // Outgoing arg space is special: its offsets are already ABI-relative
    // to caller SP and must not be shifted by the frame header size.
    if (varx != (int)emitComp->lvaOutgoingArgSpaceVar)
    {
        disp += MipsFrameHeaderSize;
    }

    instrDesc* id = emitNewInstrCns(attr, (cnsval_ssize_t)disp);
    id->idIns(ins);
    id->idInsFmt(IF_T2_A);
    id->idInsSize(ISZ_32BIT);
    id->idReg1(ireg);
    regNumber baseReg = REG_SPBASE;
    if (pBaseReg != nullptr)
    {
        *pBaseReg = baseReg;
    }
    id->idReg2(baseReg);
    dispIns(id);
    appendToCurIG(id);

    (void)pBaseReg;
    if (MipsTraceCodegenNodes())
    {
        std::fprintf(stderr,
                     "MIPS-EMIT-NOOP %s ins=%u attr=%u ireg=%d var=%d offs=%d fpBased=%d base=%d disp=%zd frame=%d\n",
                     __func__, static_cast<unsigned>(ins), static_cast<unsigned>(attr), static_cast<int>(ireg), varx,
                     offs, fpBased ? 1 : 0, base, static_cast<ssize_t>(disp), emitComp->compLclFrameSize);
        std::fflush(stderr);
    }
}

void emitter::emitIns_S_R(instruction ins, emitAttr attr, regNumber ireg, int varx, int offs)
{
    bool fpBased = false;
    int  base    = emitComp->lvaFrameAddress(varx, &fpBased);
    (void)fpBased;
    const target_ssize_t frameAndOutgoing =
        (target_ssize_t)emitComp->compLclFrameSize + (target_ssize_t)emitComp->lvaOutgoingArgSpaceSize;

    target_ssize_t disp = (target_ssize_t)base + offs;
    if (fpBased && (frameAndOutgoing > 0))
    {
        disp += frameAndOutgoing;
    }
    if (disp < 0)
    {
        // JIT stack temps can surface as negative stack displacements.
        // Materialize them in-frame so helper calls don't clobber them.
        disp = -disp - 8;
    }
    // Keep local-var accesses above the saved RA slot at 0(sp).
    // Outgoing arg space is special: its offsets are already ABI-relative
    // to caller SP and must not be shifted by the frame header size.
    if (varx != (int)emitComp->lvaOutgoingArgSpaceVar)
    {
        disp += MipsFrameHeaderSize;
    }

    instrDesc* id = emitNewInstrCns(attr, (cnsval_ssize_t)disp);
    id->idIns(ins);
    id->idInsFmt(IF_T2_A);
    id->idInsSize(ISZ_32BIT);
    id->idReg1(ireg);
    regNumber      baseReg = REG_SPBASE;
    id->idReg2(baseReg);
    dispIns(id);
    appendToCurIG(id);

    if (MipsTraceCodegenNodes())
    {
        std::fprintf(stderr,
                     "MIPS-EMIT-NOOP %s ins=%u attr=%u ireg=%d var=%d offs=%d fpBased=%d base=%d disp=%zd frame=%d\n",
                     __func__, static_cast<unsigned>(ins), static_cast<unsigned>(attr), static_cast<int>(ireg), varx,
                     offs, fpBased ? 1 : 0, base, static_cast<ssize_t>(disp), emitComp->compLclFrameSize);
        std::fflush(stderr);
    }
}

void emitter::emitIns_AR_R(instruction ins, emitAttr attr, regNumber ireg, regNumber reg, int offs)
{
    regNumber      baseReg = reg;
    target_ssize_t disp    = (target_ssize_t)offs;
    MipsNormalizeFrameBase(emitComp, &baseReg, &disp);

    if ((baseReg == REG_SPBASE) && (disp < 0) && (ireg != REG_SPBASE))
    {
        // Synthetic helper-call scratch slots are emitted as negative SP offsets.
        // Place them into the current frame range so callee frames don't clobber
        // the values before they're reloaded.
        disp = -disp - 8;
    }

    instrDesc* id = emitNewInstrCns(attr, (cnsval_ssize_t)disp);
    id->idIns(ins);
    id->idInsFmt(IF_T2_A);
    id->idInsSize(ISZ_32BIT);
    id->idReg1(ireg);
    id->idReg2(baseReg);
    dispIns(id);
    appendToCurIG(id);

    if (MipsTraceCodegenNodes())
    {
        std::fprintf(stderr, "MIPS-EMIT-NOOP %s ins=%u attr=%u ireg=%d reg=%d offs=%d\n", __func__,
                     static_cast<unsigned>(ins), static_cast<unsigned>(attr), static_cast<int>(ireg),
                     static_cast<int>(baseReg), static_cast<int>(disp));
        std::fflush(stderr);
    }
}

void emitter::emitIns_Call(const EmitCallParams& params)
{
    if ((params.callType == EC_FUNC_TOKEN) && (params.addr != nullptr))
    {
        // Direct relocatable call sequence (MIPS32 big-endian):
        //   bgezal $zero, +2
        //   nop
        //   .word target (R_MIPS_32)
        //   lw   $t9, 0($ra)
        //   jalr $ra, $t9
        //   nop
        emitIns_I(INS_bl, EA_4BYTE, 2);
        emitIns(INS_nop);

        emitAttr literalAttr = EA_SET_FLG(EA_4BYTE, EA_CNS_RELOC_FLG);
        emitIns_I(INS_bkpt, literalAttr, (target_ssize_t)(ssize_t)params.addr);

        emitIns_R_AR(INS_ldr, EA_PTRSIZE, REG_T9, REG_RA, 0);
        emitIns_R(INS_blx, EA_4BYTE, REG_T9);
        emitIns(INS_nop);
        return;
    }

    instrDesc* id = emitNewInstrSmall(EA_4BYTE);
    id->idIns(INS_blx);
    id->idInsFmt(IF_T2_A);
    id->idInsSize(ISZ_32BIT);
    id->idReg1(params.ireg);
    id->idReg2(REG_NA);
    id->idSmallCns(0);
    dispIns(id);
    appendToCurIG(id);

    (void)params;
    if (MipsTraceCodegenNodes())
    {
        std::fprintf(stderr, "MIPS-EMIT-NOOP %s\n", __func__);
        std::fflush(stderr);
    }
}

void emitter::emitIns_R_AR(instruction ins, emitAttr attr, regNumber ireg, regNumber reg, int offs)
{
    regNumber      baseReg = reg;
    target_ssize_t disp    = (target_ssize_t)offs;
    MipsNormalizeFrameBase(emitComp, &baseReg, &disp);

    instrDesc* id = emitNewInstrCns(attr, (cnsval_ssize_t)disp);
    id->idIns(ins);
    id->idInsFmt(IF_T2_A);
    id->idInsSize(ISZ_32BIT);
    id->idReg1(ireg);
    id->idReg2(baseReg);
    dispIns(id);
    appendToCurIG(id);

    if (MipsTraceCodegenNodes())
    {
        std::fprintf(stderr, "MIPS-EMIT-NOOP %s ins=%u attr=%u ireg=%d reg=%d offs=%d\n", __func__,
                     static_cast<unsigned>(ins), static_cast<unsigned>(attr), static_cast<int>(ireg),
                     static_cast<int>(baseReg), static_cast<int>(disp));
        std::fflush(stderr);
    }
}

size_t emitter::emitOutputInstr(insGroup* ig, instrDesc* id, BYTE** dp)
{
    BYTE* dst = *dp;
    size_t descSize = emitSizeOfInsDsc(id);
    auto getInstrCns = [id]() -> ssize_t {
        if (id->idIsLargeCns())
        {
            return (ssize_t)((instrDescCns*)id)->idcCnsVal;
        }
        return (ssize_t)id->idSmallCns();
    };

    uint32_t code = 0x00000000u;
    switch (id->idIns())
    {
        case INS_cmp:
        {
            unsigned rs = MipsRegOrZero(id->idReg1());
            unsigned rd = MipsRegOrZero(REG_R1);
            if (id->idReg2() == REG_NA)
            {
                code = MipsEncodeI(0x09u, rs, rd, (int16_t)(-getInstrCns()));
            }
            else
            {
                unsigned rt = MipsRegOrZero(id->idReg2());
                code        = MipsEncodeR(rs, rt, rd, 0u, 0x23u);
            }
            break;
        }

        case INS_tst:
        {
            unsigned rs = MipsRegOrZero(id->idReg1());
            unsigned rd = MipsRegOrZero(REG_R1);
            if (id->idReg2() == REG_NA)
            {
                code = MipsEncodeI(0x0Cu, rs, rd, (int16_t)getInstrCns());
            }
            else
            {
                unsigned rt = MipsRegOrZero(id->idReg2());
                code        = MipsEncodeR(rs, rt, rd, 0u, 0x24u);
            }
            break;
        }

        case INS_cmn:
        {
            unsigned rs = MipsRegOrZero(id->idReg1());
            unsigned rd = MipsRegOrZero(REG_R1);
            if (id->idReg2() == REG_NA)
            {
                code = MipsEncodeI(0x09u, rs, rd, (int16_t)getInstrCns());
            }
            else
            {
                unsigned rt = MipsRegOrZero(id->idReg2());
                code        = MipsEncodeR(rs, rt, rd, 0u, 0x21u);
            }
            break;
        }

        case INS_teq:
        {
            unsigned rs = MipsRegOrZero(id->idReg1());
            unsigned rd = MipsRegOrZero(REG_R1);
            if (id->idReg2() == REG_NA)
            {
                code = MipsEncodeI(0x0Eu, rs, rd, (int16_t)getInstrCns());
            }
            else
            {
                unsigned rt = MipsRegOrZero(id->idReg2());
                code        = MipsEncodeR(rs, rt, rd, 0u, 0x26u);
            }
            break;
        }

        case INS_mov:
        {
            unsigned rd = MipsRegOrZero(id->idReg1());
            if (id->idReg2() == REG_NA)
            {
                code = MipsEncodeI(0x09u, 0u, rd, (int16_t)getInstrCns());
            }
            else
            {
                unsigned rs = MipsRegOrZero(id->idReg2());
                code        = MipsEncodeR(rs, 0u, rd, 0u, 0x21u);
            }
            break;
        }

        case INS_add:
        {
            unsigned rd = MipsRegOrZero(id->idReg1());
            if (id->idReg2() == REG_NA)
            {
                code = MipsEncodeI(0x09u, rd, rd, (int16_t)getInstrCns());
            }
            else
            {
                unsigned rt = MipsRegOrZero(id->idReg2());
                code        = MipsEncodeR(rd, rt, rd, 0u, 0x21u);
            }
            break;
        }

        case INS_sub:
        {
            unsigned rd = MipsRegOrZero(id->idReg1());
            if (id->idReg2() == REG_NA)
            {
                ssize_t cns = getInstrCns();
                code        = MipsEncodeI(0x09u, rd, rd, (int16_t)(-cns));
            }
            else
            {
                unsigned rt = MipsRegOrZero(id->idReg2());
                code        = MipsEncodeR(rd, rt, rd, 0u, 0x23u);
            }
            break;
        }

        case INS_and:
        {
            unsigned rd = MipsRegOrZero(id->idReg1());
            if (id->idReg2() == REG_NA)
            {
                code = MipsEncodeI(0x0Cu, rd, rd, (int16_t)getInstrCns());
            }
            else
            {
                unsigned rt = MipsRegOrZero(id->idReg2());
                code        = MipsEncodeR(rd, rt, rd, 0u, 0x24u);
            }
            break;
        }

        case INS_mul:
        {
            unsigned rd = MipsRegOrZero(id->idReg1());
            unsigned rt = (id->idReg2() == REG_NA) ? rd : MipsRegOrZero(id->idReg2());
            unsigned rs = rd;
            code        = ((0x1Cu & 0x3Fu) << 26) | ((rs & 0x1Fu) << 21) | ((rt & 0x1Fu) << 16) |
                   ((rd & 0x1Fu) << 11) | 0x02u;
            break;
        }

        case INS_lsl:
        {
            unsigned rd = MipsRegOrZero(id->idReg1());
            if ((id->idReg2() != REG_NA) && (getInstrCns() == 0))
            {
                unsigned rs = MipsRegOrZero(id->idReg2());
                unsigned rt = rd;
                code        = MipsEncodeR(rs, rt, rd, 0u, 0x04u);
            }
            else
            {
                unsigned rt    = (id->idReg2() == REG_NA) ? rd : MipsRegOrZero(id->idReg2());
                unsigned shamt = static_cast<unsigned>(getInstrCns()) & 31u;
                code           = MipsEncodeR(0u, rt, rd, shamt, 0x00u);
            }
            break;
        }

        case INS_lsr:
        {
            unsigned rd = MipsRegOrZero(id->idReg1());
            if ((id->idReg2() != REG_NA) && (getInstrCns() == 0))
            {
                unsigned rs = MipsRegOrZero(id->idReg2());
                unsigned rt = rd;
                code        = MipsEncodeR(rs, rt, rd, 0u, 0x06u);
            }
            else
            {
                unsigned rt    = (id->idReg2() == REG_NA) ? rd : MipsRegOrZero(id->idReg2());
                unsigned shamt = static_cast<unsigned>(getInstrCns()) & 31u;
                code           = MipsEncodeR(0u, rt, rd, shamt, 0x02u);
            }
            break;
        }

        case INS_asr:
        {
            unsigned rd = MipsRegOrZero(id->idReg1());
            if ((id->idReg2() != REG_NA) && (getInstrCns() == 0))
            {
                unsigned rs = MipsRegOrZero(id->idReg2());
                unsigned rt = rd;
                code        = MipsEncodeR(rs, rt, rd, 0u, 0x07u);
            }
            else
            {
                unsigned rt    = (id->idReg2() == REG_NA) ? rd : MipsRegOrZero(id->idReg2());
                unsigned shamt = static_cast<unsigned>(getInstrCns()) & 31u;
                code           = MipsEncodeR(0u, rt, rd, shamt, 0x03u);
            }
            break;
        }

        case INS_movw:
            code = MipsEncodeI(0x0Fu, 0u, MipsRegOrZero(id->idReg1()), (int16_t)getInstrCns());
            break;

        case INS_bl:
        case INS_b:
        case INS_beq:
        case INS_bne:
        case INS_blt:
        case INS_bge:
        case INS_bgt:
        case INS_ble:
        case INS_blo:
        case INS_bhs:
        case INS_bhi:
        case INS_bls:
        case INS_bmi:
        case INS_bpl:
        case INS_bvs:
        case INS_bvc:
        case INS_cbz:
        case INS_cbnz:
        {
            ID_OPS idOp = (ID_OPS)emitFmtToOps[id->idInsFmt()];
            if ((id->idIns() == INS_bl) && (idOp != ID_OP_JMP))
            {
                // bgezal $zero, imm16 (unconditional branch-and-link)
                code = MipsEncodeI(0x01u, 0u, 0x11u, (int16_t)getInstrCns());
                break;
            }

            instrDescJmp* jmp    = (instrDescJmp*)id;
            UNATIVE_OFFSET srcOffs = emitCurCodeOffs(dst);
            UNATIVE_OFFSET dstOffs = 0;
            if (jmp->idAddr()->iiaHasInstrCount())
            {
                int      instrCount = jmp->idAddr()->iiaGetInstrCount();
                unsigned insNum     = emitFindInsNum(ig, id);
                dstOffs             = ig->igOffs + emitFindOffset(ig, (insNum + 1 + instrCount));
            }
            else
            {
                dstOffs = jmp->idAddr()->iiaIGlabel->igOffs;
            }

            ssize_t dist = (ssize_t)dstOffs - (ssize_t)(srcOffs + 4);
            assert((dist & 3) == 0);
            int16_t imm16 = (int16_t)(dist >> 2);

            unsigned cmpReg = MipsRegOrZero(REG_R1);
            switch (id->idIns())
            {
                case INS_bl:
                    code = MipsEncodeI(0x01u, 0u, 0x11u, imm16);
                    break;
                case INS_b:
                    code = MipsEncodeI(0x04u, 0u, 0u, imm16);
                    break;
                case INS_beq:
                    code = MipsEncodeI(0x04u, cmpReg, 0u, imm16);
                    break;
                case INS_bne:
                    code = MipsEncodeI(0x05u, cmpReg, 0u, imm16);
                    break;
                case INS_blt:
                case INS_blo:
                case INS_bmi:
                    code = MipsEncodeI(0x01u, cmpReg, 0x00u, imm16);
                    break;
                case INS_bge:
                case INS_bhs:
                case INS_bpl:
                    code = MipsEncodeI(0x01u, cmpReg, 0x01u, imm16);
                    break;
                case INS_bgt:
                case INS_bhi:
                    code = MipsEncodeI(0x07u, cmpReg, 0u, imm16);
                    break;
                case INS_ble:
                case INS_bls:
                    code = MipsEncodeI(0x06u, cmpReg, 0u, imm16);
                    break;
                case INS_bvs:
                    code = MipsEncodeI(0x05u, cmpReg, cmpReg, imm16);
                    break;
                case INS_bvc:
                    code = MipsEncodeI(0x04u, 0u, 0u, imm16);
                    break;
                case INS_cbz:
                    code = MipsEncodeI(0x04u, MipsRegOrZero(id->idReg1()), 0u, imm16);
                    break;
                case INS_cbnz:
                    code = MipsEncodeI(0x05u, MipsRegOrZero(id->idReg1()), 0u, imm16);
                    break;
                default:
                    unreached();
            }
            break;
        }

        case INS_lea:
        {
            unsigned rt = MipsRegOrZero(id->idReg1());
            unsigned rs = (id->idReg2() == REG_NA) ? MipsRegOrZero(REG_SP) : MipsRegOrZero(id->idReg2());
            ssize_t imm = getInstrCns();
            if ((rs == MipsRegOrZero(REG_SPBASE)) && (imm < 0) && (rt != MipsRegOrZero(REG_SPBASE)))
            {
                imm -= MipsBelowSpScratchGap;
            }
            code = MipsEncodeI(0x09u, rs, rt, (int16_t)imm);
            break;
        }

        case INS_str:
        {
            unsigned rs = MipsRegOrZero(id->idReg2());
            unsigned rt = MipsRegOrZero(id->idReg1());
            ssize_t imm = getInstrCns();
            if ((rs == MipsRegOrZero(REG_SPBASE)) && (imm < 0) && (rt != MipsRegOrZero(REG_SPBASE)))
            {
                imm -= MipsBelowSpScratchGap;
            }
            code = MipsEncodeI(0x2Bu, rs, rt, (int16_t)imm);
            break;
        }

        case INS_strb:
            code = MipsEncodeI(0x28u, MipsRegOrZero(id->idReg2()), MipsRegOrZero(id->idReg1()),
                               (int16_t)getInstrCns());
            break;

        case INS_strh:
            code = MipsEncodeI(0x29u, MipsRegOrZero(id->idReg2()), MipsRegOrZero(id->idReg1()),
                               (int16_t)getInstrCns());
            break;

        case INS_ldr:
        {
            unsigned rs = MipsRegOrZero(id->idReg2());
            unsigned rt = MipsRegOrZero(id->idReg1());
            ssize_t imm = getInstrCns();
            if ((rs == MipsRegOrZero(REG_SPBASE)) && (imm < 0) && (rt != MipsRegOrZero(REG_SPBASE)))
            {
                imm -= MipsBelowSpScratchGap;
            }
            code = MipsEncodeI(0x23u, rs, rt, (int16_t)imm);
            break;
        }

        case INS_ldrb:
            code = MipsEncodeI(0x24u, MipsRegOrZero(id->idReg2()), MipsRegOrZero(id->idReg1()),
                               (int16_t)getInstrCns());
            break;

        case INS_ldrh:
            code = MipsEncodeI(0x25u, MipsRegOrZero(id->idReg2()), MipsRegOrZero(id->idReg1()),
                               (int16_t)getInstrCns());
            break;

        case INS_bkpt:
            if (id->idIsCnsReloc())
            {
                code = (uint32_t)(target_ssize_t)getInstrCns();
                MipsWriteWord(dst, code);
                emitRecordRelocation(dst, reinterpret_cast<BYTE*>((uintptr_t)getInstrCns()), CorInfoReloc::DIRECT);
                dst += 4;
                *dp = dst;
                if (MipsTraceCodegenNodes())
                {
                    ssize_t cns = getInstrCns();
                    std::fprintf(stderr,
                                 "MIPS-EMIT-OUT ins=%s reg1=%d reg2=%d cns=%zd code=0x%08x est=%u dsc=%zu\n",
                                 codeGen->genInsName(id->idIns()), static_cast<int>(id->idReg1()),
                                 static_cast<int>(id->idReg2()), cns, static_cast<unsigned>(code),
                                 static_cast<unsigned>(id->idCodeSize()), descSize);
                    std::fflush(stderr);
                }
                return descSize;
            }
            code = 0x00000000u;
            break;

        case INS_bx:
            code = MipsEncodeR(MipsRegOrZero(id->idReg1()), 0u, 0u, 0u, 0x08u);
            break;

        case INS_blx:
            code = MipsEncodeR(MipsRegOrZero(id->idReg1()), 0u, MipsRegOrZero(REG_RA), 0u, 0x09u);
            break;

        default:
            code = 0x00000000u;
            break;
    }

    MipsWriteWord(dst, code);
    dst += 4;

    *dp = dst;

    (void)ig;
    if (MipsTraceCodegenNodes())
    {
        ssize_t cns = getInstrCns();
        std::fprintf(stderr,
                     "MIPS-EMIT-OUT ins=%s reg1=%d reg2=%d cns=%zd code=0x%08x est=%u dsc=%zu\n",
                     codeGen->genInsName(id->idIns()), static_cast<int>(id->idReg1()), static_cast<int>(id->idReg2()),
                     cns, static_cast<unsigned>(code), static_cast<unsigned>(id->idCodeSize()), descSize);
        std::fflush(stderr);
    }
    return descSize;
}

void emitter::emitSetShortJump(instrDescJmp* id)
{
    if (id->idjKeepLong)
    {
        return;
    }

    id->idjShort = true;
    id->idInsSize(ISZ_32BIT);
}

const instruction emitJumpKindInstructions[] = {
    INS_nop,

#define JMP_SMALL(en, rev, ins) INS_##ins,
#include "emitjmps.h"
};

const emitJumpKind emitReverseJumpKinds[] = {
    EJ_NONE,

#define JMP_SMALL(en, rev, ins) EJ_##rev,
#include "emitjmps.h"
};

/*static*/ instruction emitter::emitJumpKindToIns(emitJumpKind jumpKind)
{
    assert((unsigned)jumpKind < ArrLen(emitJumpKindInstructions));
    return emitJumpKindInstructions[jumpKind];
}

/*static*/ emitJumpKind emitter::emitInsToJumpKind(instruction ins)
{
    for (unsigned i = 0; i < ArrLen(emitJumpKindInstructions); i++)
    {
        if (ins == emitJumpKindInstructions[i])
        {
            emitJumpKind ret = (emitJumpKind)i;
            assert(EJ_NONE < ret && ret < EJ_COUNT);
            return ret;
        }
    }
    unreached();
}

emitJumpKind emitter::emitReverseJumpKind(emitJumpKind jumpKind)
{
    assert(jumpKind < EJ_COUNT);
    return emitReverseJumpKinds[jumpKind];
}

void emitter::emitIns_J(instruction ins, BasicBlock* dst, int instrCount)
{
    insFormat fmt = IF_NONE;
    switch (ins)
    {
        case INS_b:
        case INS_bl:
            fmt = IF_T2_J2;
            break;

        case INS_beq:
        case INS_bne:
        case INS_bhs:
        case INS_blo:
        case INS_bmi:
        case INS_bpl:
        case INS_bvs:
        case INS_bvc:
        case INS_bhi:
        case INS_bls:
        case INS_bge:
        case INS_blt:
        case INS_bgt:
        case INS_ble:
            fmt = IF_T2_J1;
            break;

        default:
            unreached();
    }

    instrDescJmp* id = emitNewInstrJmp();
    id->idIns(ins);
    id->idInsFmt(fmt);
    id->idInsSize(ISZ_32BIT);
    id->idjShort = 0;

    if (dst != nullptr)
    {
        assert(dst->HasFlag(BBF_HAS_LABEL));
        id->idAddr()->iiaBBlabel = dst;
        id->idjKeepLong          = emitComp->fgInDifferentRegions(emitComp->compCurBB, dst);
    }
    else
    {
        assert(instrCount != 0);
        id->idAddr()->iiaSetInstrCount(instrCount);
        id->idjKeepLong = false;
        id->idSetIsBound();
        emitSetShortJump(id);
    }

    id->idjIG   = emitCurIG;
    id->idjOffs = emitCurIGsize;
    id->idjNext = emitCurIGjmpList;
    emitCurIGjmpList = id;

#if EMITTER_STATS
    emitTotalIGjmps++;
#endif

    appendToCurIG(id);

    // MIPS branch delay slot: keep behavior deterministic in bring-up mode
    // by always emitting a nop after each emitted branch/jump.
    emitIns(INS_nop);
}

void emitter::emitIns(instruction ins)
{
    instrDesc* id  = emitNewInstrSmall(EA_4BYTE);
    insFormat  fmt = IF_T2_A;
    insSize    isz = ISZ_32BIT;

    id->idIns(ins);
    id->idInsFmt(fmt);
    id->idInsSize(isz);

    dispIns(id);
    appendToCurIG(id);

    if (MipsTraceCodegenNodes())
    {
        std::fprintf(stderr, "MIPS-EMIT-NOOP emitIns ins=%u\n", static_cast<unsigned>(ins));
        std::fflush(stderr);
    }
}

void emitter::emitIns_I(instruction ins, emitAttr attr, target_ssize_t imm)
{
    instrDesc* id = emitNewInstrCns(attr, (cnsval_ssize_t)imm);
    id->idSetRelocFlags(attr);
    id->idIns(ins);
    id->idInsFmt(IF_T2_A);
    id->idInsSize(ISZ_32BIT);
    id->idReg1(REG_NA);
    id->idReg2(REG_NA);
    dispIns(id);
    appendToCurIG(id);

    (void)imm;
    if (MipsTraceCodegenNodes())
    {
        std::fprintf(stderr, "MIPS-EMIT-NOOP %s ins=%u attr=%u imm=%zd\n", __func__, static_cast<unsigned>(ins),
                     static_cast<unsigned>(attr), static_cast<ssize_t>(imm));
        std::fflush(stderr);
    }
}

void emitter::emitIns_R(instruction ins, emitAttr attr, regNumber reg)
{
    instrDesc* id = emitNewInstrSmall(attr);
    id->idIns(ins);
    id->idInsFmt(IF_T2_A);
    id->idInsSize(ISZ_32BIT);
    id->idReg1(reg);
    id->idReg2(REG_NA);
    id->idSmallCns(0);
    dispIns(id);
    appendToCurIG(id);

    if (MipsTraceCodegenNodes())
    {
        std::fprintf(stderr, "MIPS-EMIT-NOOP %s ins=%u attr=%u reg=%d\n", __func__, static_cast<unsigned>(ins),
                     static_cast<unsigned>(attr), static_cast<int>(reg));
        std::fflush(stderr);
    }
}

void Lowering::LowerRotate(GenTree* tree)
{
    if (tree->OperIs(GT_ROL))
    {
        GenTree* rotatedValue        = tree->AsOp()->gtOp1;
        unsigned rotatedValueBitSize = genTypeSize(rotatedValue->gtType) * 8;
        GenTree* rotateLeftIndexNode = tree->AsOp()->gtOp2;

        if (rotateLeftIndexNode->IsCnsIntOrI())
        {
            ssize_t rotateLeftIndex                    = rotateLeftIndexNode->AsIntCon()->gtIconVal;
            ssize_t rotateRightIndex                   = rotatedValueBitSize - rotateLeftIndex;
            rotateLeftIndexNode->AsIntCon()->gtIconVal = rotateRightIndex;
        }
        else
        {
            GenTree* tmp = comp->gtNewOperNode(GT_NEG, genActualType(rotateLeftIndexNode->gtType), rotateLeftIndexNode);
            BlockRange().InsertAfter(rotateLeftIndexNode, tmp);
            tree->AsOp()->gtOp2 = tmp;
        }

        tree->ChangeOper(GT_ROR);
    }

    ContainCheckShiftRotate(tree->AsOp());
}

GenTree* Lowering::LowerStoreLoc(GenTreeLclVarCommon* tree)
{
    return MipsNextOrNull(tree);
}

void Lowering::LowerPutArgStk(GenTreePutArgStk* putArgNode)
{
    (void)putArgNode;
}

void Lowering::ContainCheckMul(GenTreeOp* node)
{
    (void)node;
}

void Lowering::LowerBlockStore(GenTreeBlk* blkNode)
{
    (void)blkNode;
}

GenTree* Lowering::LowerStoreIndir(GenTreeStoreInd* node)
{
    return MipsNextOrNull(node);
}

void Lowering::ContainCheckCast(GenTreeCast* node)
{
    (void)node;
}

void Lowering::ContainCheckIndir(GenTreeIndir* indirNode)
{
    (void)indirNode;
}

void Lowering::ContainCheckBinary(GenTreeOp* node)
{
    (void)node;
}

void Lowering::ContainCheckSelect(GenTreeOp* select)
{
    (void)select;
}

void Lowering::ContainCheckCompare(GenTreeOp* node)
{
    (void)node;
}

bool Lowering::IsCallTargetInRange(void* addr)
{
    (void)addr;
    return false;
}

void Lowering::ContainCheckDivOrMod(GenTreeOp* node)
{
    (void)node;
}

GenTree* Lowering::LowerBinaryArithmetic(GenTreeOp* binOp)
{
    return MipsNextOrNull(binOp);
}

void Lowering::ContainCheckStoreIndir(GenTreeStoreInd* indirNode)
{
    (void)indirNode;
}

void Lowering::ContainCheckShiftRotate(GenTreeOp* node)
{
    (void)node;
}

void Lowering::ContainCheckCallOperands(GenTreeCall* call)
{
    (void)call;
}

GenTree* Lowering::LowerMul(GenTreeOp* mul)
{
    return MipsNextOrNull(mul);
}

void Lowering::LowerCast(GenTree* node)
{
    (void)node;
}

int CodeGenInterface::genSPtoFPdelta() const
{
    return 0;
}

int CodeGenInterface::genTotalFrameSize() const
{
    return 0;
}

int CodeGenInterface::genCallerSPtoFPdelta() const
{
    return 0;
}

int CodeGenInterface::genCallerSPtoInitialSPdelta() const
{
    return 0;
}

bool Lowering::IsContainableImmed(GenTree* parentNode, GenTree* childNode) const
{
    (void)parentNode;
    (void)childNode;
    return false;
}

void Lowering::ContainCheckStoreLoc(GenTreeLclVarCommon* storeLoc) const
{
    (void)storeLoc;
}

size_t emitter::emitSizeOfInsDsc(instrDesc* id) const
{
    if (emitIsSmallInsDsc(id))
    {
        return SMALL_IDSC_SIZE;
    }

    assert((unsigned)id->idInsFmt() < emitFmtCount);
    ID_OPS idOp         = (ID_OPS)emitFmtToOps[id->idInsFmt()];
    bool   isCallIns    = (id->idIns() == INS_bl) || (id->idIns() == INS_blx);
    bool   maybeCallIns = (id->idIns() == INS_b) || (id->idIns() == INS_bx);

    assert(!isCallIns || idOp == ID_OP_CALL || idOp == ID_OP_SPEC || idOp == ID_OP_JMP);

    switch (idOp)
    {
        case ID_OP_NONE:
            break;
        case ID_OP_JMP:
            return sizeof(instrDescJmp);
        case ID_OP_LBL:
            return sizeof(instrDescLbl);
        case ID_OP_CALL:
        case ID_OP_SPEC:
            assert(isCallIns || maybeCallIns);
            if (id->idIsLargeCall())
            {
                return sizeof(instrDescCGCA);
            }
            assert(!id->idIsLargeDsp());
            assert(!id->idIsLargeCns());
            return sizeof(instrDesc);
        default:
            NO_WAY("unexpected instruction descriptor format");
            break;
    }

    if (id->idIsLargeCns())
    {
        if (id->idIsLargeDsp())
        {
            return sizeof(instrDescCnsDsp);
        }
        return sizeof(instrDescCns);
    }

    if (id->idIsLargeDsp())
    {
        return sizeof(instrDescDsp);
    }

    return sizeof(instrDesc);
}

#endif // TARGET_MIPS
