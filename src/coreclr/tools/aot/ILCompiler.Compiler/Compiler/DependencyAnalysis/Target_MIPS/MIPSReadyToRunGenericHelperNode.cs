// Licensed to the .NET Foundation under one or more agreements.
// The .NET Foundation licenses this file to you under the MIT license.

using System;

using Internal.TypeSystem;

namespace ILCompiler.DependencyAnalysis
{
    public partial class ReadyToRunGenericHelperNode
    {
        protected const int MipsRegZero = 0;
        protected const int MipsRegV0 = 2;
        protected const int MipsRegA0 = 4;
        protected const int MipsRegA1 = 5;
        protected const int MipsRegA2 = 6;
        protected const int MipsRegSp = 29;
        protected const int MipsRegT8 = 24;
        protected const int MipsRegT9 = 25;
        protected const int MipsRegRa = 31;

        protected static uint MipsEncodeR(uint rs, uint rt, uint rd, uint sa, uint funct)
            => (rs << 21) | (rt << 16) | (rd << 11) | (sa << 6) | funct;

        protected static uint MipsEncodeI(uint opcode, uint rs, uint rt, short imm)
            => (opcode << 26) | (rs << 21) | (rt << 16) | (ushort)imm;

        protected static void EmitMove(ref ObjectDataBuilder builder, int dstReg, int srcReg)
            => builder.EmitUInt(MipsEncodeR((uint)srcReg, MipsRegZero, (uint)dstReg, 0, 0x21)); // addu dst, src, zero

        protected static void EmitAddiu(ref ObjectDataBuilder builder, int dstReg, int srcReg, int imm16)
            => builder.EmitUInt(MipsEncodeI(0x09, (uint)srcReg, (uint)dstReg, checked((short)imm16))); // addiu

        protected static void EmitLui(ref ObjectDataBuilder builder, int dstReg, int imm16)
            => builder.EmitUInt(MipsEncodeI(0x0F, MipsRegZero, (uint)dstReg, checked((short)imm16))); // lui

        protected static void EmitLw(ref ObjectDataBuilder builder, int dstReg, int baseReg, int imm16)
            => builder.EmitUInt(MipsEncodeI(0x23, (uint)baseReg, (uint)dstReg, checked((short)imm16))); // lw

        protected static void EmitSw(ref ObjectDataBuilder builder, int srcReg, int baseReg, int imm16)
            => builder.EmitUInt(MipsEncodeI(0x2B, (uint)baseReg, (uint)srcReg, checked((short)imm16))); // sw

        protected static void EmitAddu(ref ObjectDataBuilder builder, int dstReg, int lhsReg, int rhsReg)
            => builder.EmitUInt(MipsEncodeR((uint)lhsReg, (uint)rhsReg, (uint)dstReg, 0, 0x21)); // addu dst, lhs, rhs

        protected static bool FitsSigned16(int value)
            => value >= short.MinValue && value <= short.MaxValue;

        protected static void EmitLoadImm32(ref ObjectDataBuilder builder, int dstReg, int value)
        {
            if (FitsSigned16(value))
            {
                EmitAddiu(ref builder, dstReg, MipsRegZero, value);
                return;
            }

            int hi = (value + 0x8000) >> 16;
            int lo = value - (hi << 16);
            EmitLui(ref builder, dstReg, hi);
            if (lo != 0)
            {
                EmitAddiu(ref builder, dstReg, dstReg, lo);
            }
        }

        protected static void EmitAddImm32(ref ObjectDataBuilder builder, int dstReg, int srcReg, int value, int scratchReg)
        {
            if (FitsSigned16(value))
            {
                EmitAddiu(ref builder, dstReg, srcReg, value);
                return;
            }

            EmitLoadImm32(ref builder, scratchReg, value);
            EmitAddu(ref builder, dstReg, srcReg, scratchReg);
        }

        protected static void EmitJalr(ref ObjectDataBuilder builder, int reg)
        {
            builder.EmitUInt(MipsEncodeR((uint)reg, MipsRegZero, MipsRegRa, 0, 0x09)); // jalr reg
            builder.EmitUInt(0); // nop (delay slot)
        }

        protected static void EmitEnter(ref ObjectDataBuilder builder)
        {
            EmitAddiu(ref builder, MipsRegSp, MipsRegSp, -4);
            EmitSw(ref builder, MipsRegRa, MipsRegSp, 0);
        }

        protected static void EmitReturn(ref ObjectDataBuilder builder)
        {
            EmitLw(ref builder, MipsRegRa, MipsRegSp, 0);
            builder.EmitUInt(MipsEncodeR((uint)MipsRegRa, MipsRegZero, MipsRegZero, 0, 0x08)); // jr ra
            EmitAddiu(ref builder, MipsRegSp, MipsRegSp, 4); // delay slot
        }

        protected static void EmitLoadAddressFromLiteral(ref ObjectDataBuilder builder, int dstReg, ISymbolNode symbol, int delta = 0)
        {
            builder.EmitUInt(MipsEncodeI(0x01, MipsRegZero, 0x11, 2)); // bal +2 instructions
            builder.EmitUInt(0); // nop (delay slot)
            builder.EmitReloc(symbol, RelocType.IMAGE_REL_BASED_HIGHLOW, delta);
            EmitLw(ref builder, dstReg, MipsRegRa, 0);
        }

        protected static void EmitCallHelper(ref ObjectDataBuilder builder, ISymbolNode helperSymbol)
        {
            EmitLoadAddressFromLiteral(ref builder, MipsRegT9, helperSymbol);
            EmitJalr(ref builder, MipsRegT9);
        }

        private int GetContextRegister()
        {
            return _id == ReadyToRunHelperId.DelegateCtor ? MipsRegA2 : MipsRegA0;
        }

        private void EmitDictionaryLookup(NodeFactory factory,
                                          ref ObjectDataBuilder builder,
                                          int contextReg,
                                          int resultReg,
                                          GenericLookupResult lookup,
                                          bool relocsOnly)
        {
            int dictionarySlot = 0;
            if (!relocsOnly)
            {
                if (!factory.GenericDictionaryLayout(_dictionaryOwner).TryGetSlotForEntry(lookup, out dictionarySlot))
                {
                    EmitMove(ref builder, resultReg, MipsRegZero);
                    return;
                }
            }

            int byteOffset = dictionarySlot * factory.Target.PointerSize;
            if (FitsSigned16(byteOffset))
            {
                EmitLw(ref builder, resultReg, contextReg, byteOffset);
            }
            else
            {
                EmitAddImm32(ref builder, MipsRegT9, contextReg, byteOffset, MipsRegT8);
                EmitLw(ref builder, resultReg, MipsRegT9, 0);
            }
        }

        protected override void EmitCode(NodeFactory factory, ref ObjectDataBuilder mipsBuilder, bool relocsOnly)
        {
            EmitLoadGenericContext(factory, ref mipsBuilder, relocsOnly);

            int contextRegister = GetContextRegister();
            EmitEnter(ref mipsBuilder);

            switch (_id)
            {
                case ReadyToRunHelperId.GetNonGCStaticBase:
                    {
                        EmitDictionaryLookup(factory, ref mipsBuilder, contextRegister, MipsRegV0, _lookupSignature, relocsOnly);
                        if (TriggersLazyStaticConstructor(factory))
                        {
                            int cctorContextSize = NonGCStaticsNode.GetClassConstructorContextSize(factory.Target);
                            EmitMove(ref mipsBuilder, MipsRegA1, MipsRegV0);
                            EmitAddImm32(ref mipsBuilder, MipsRegA0, MipsRegV0, -cctorContextSize, MipsRegT9);
                            EmitCallHelper(ref mipsBuilder, factory.HelperEntrypoint(HelperEntrypoint.EnsureClassConstructorRunAndReturnNonGCStaticBase));
                        }
                        EmitReturn(ref mipsBuilder);
                        return;
                    }

                case ReadyToRunHelperId.GetGCStaticBase:
                    {
                        EmitDictionaryLookup(factory, ref mipsBuilder, contextRegister, MipsRegV0, _lookupSignature, relocsOnly);
                        if (factory.Target.SupportsRelativePointers)
                        {
                            EmitMove(ref mipsBuilder, MipsRegA0, MipsRegV0);
                        }
                        EmitLw(ref mipsBuilder, MipsRegV0, MipsRegV0, 0);
                        if (factory.Target.SupportsRelativePointers)
                        {
                            EmitAddu(ref mipsBuilder, MipsRegV0, MipsRegV0, MipsRegA0);
                        }

                        if (TriggersLazyStaticConstructor(factory))
                        {
                            var nonGcRegionLookup = factory.GenericLookup.TypeNonGCStaticBase((MetadataType)_target);
                            EmitDictionaryLookup(factory, ref mipsBuilder, contextRegister, MipsRegA0, nonGcRegionLookup, relocsOnly);

                            int cctorContextSize = NonGCStaticsNode.GetClassConstructorContextSize(factory.Target);
                            EmitMove(ref mipsBuilder, MipsRegA1, MipsRegV0);
                            EmitAddImm32(ref mipsBuilder, MipsRegA0, MipsRegA0, -cctorContextSize, MipsRegT9);
                            EmitCallHelper(ref mipsBuilder, factory.HelperEntrypoint(HelperEntrypoint.EnsureClassConstructorRunAndReturnGCStaticBase));
                        }

                        EmitReturn(ref mipsBuilder);
                        return;
                    }

                case ReadyToRunHelperId.GetThreadStaticBase:
                    {
                        EmitDictionaryLookup(factory, ref mipsBuilder, contextRegister, MipsRegA1, _lookupSignature, relocsOnly);
                        EmitLw(ref mipsBuilder, MipsRegA0, MipsRegA1, 0);
                        EmitLw(ref mipsBuilder, MipsRegA1, MipsRegA1, factory.Target.PointerSize);

                        ISymbolNode helperEntrypoint;
                        if (TriggersLazyStaticConstructor(factory))
                        {
                            var nonGcRegionLookup = factory.GenericLookup.TypeNonGCStaticBase((MetadataType)_target);
                            EmitDictionaryLookup(factory, ref mipsBuilder, contextRegister, MipsRegA2, nonGcRegionLookup, relocsOnly);
                            int cctorContextSize = NonGCStaticsNode.GetClassConstructorContextSize(factory.Target);
                            EmitAddImm32(ref mipsBuilder, MipsRegA2, MipsRegA2, -cctorContextSize, MipsRegT9);
                            helperEntrypoint = factory.HelperEntrypoint(HelperEntrypoint.EnsureClassConstructorRunAndReturnThreadStaticBase);
                        }
                        else
                        {
                            helperEntrypoint = factory.HelperEntrypoint(HelperEntrypoint.GetThreadStaticBaseForType);
                        }

                        EmitCallHelper(ref mipsBuilder, helperEntrypoint);
                        EmitReturn(ref mipsBuilder);
                        return;
                    }

                case ReadyToRunHelperId.TypeHandle:
                case ReadyToRunHelperId.NecessaryTypeHandle:
                case ReadyToRunHelperId.MetadataTypeHandle:
                case ReadyToRunHelperId.MethodHandle:
                case ReadyToRunHelperId.FieldHandle:
                case ReadyToRunHelperId.MethodDictionary:
                case ReadyToRunHelperId.MethodEntry:
                case ReadyToRunHelperId.VirtualDispatchCell:
                case ReadyToRunHelperId.DefaultConstructor:
                case ReadyToRunHelperId.ObjectAllocator:
                case ReadyToRunHelperId.TypeHandleForCasting:
                case ReadyToRunHelperId.ConstrainedDirectCall:
                    EmitDictionaryLookup(factory, ref mipsBuilder, contextRegister, MipsRegV0, _lookupSignature, relocsOnly);
                    EmitReturn(ref mipsBuilder);
                    return;
            }

            base.EmitCode(factory, ref mipsBuilder, relocsOnly);
        }

        protected virtual void EmitLoadGenericContext(NodeFactory factory, ref ObjectDataBuilder mipsBuilder, bool relocsOnly)
        {
            // Lookup-from-dictionary: context is already passed in the context register.
            // DelegateCtor special context setup is intentionally left to callers/ABI.
        }
    }

    public partial class ReadyToRunGenericLookupFromTypeNode
    {
        protected override void EmitLoadGenericContext(NodeFactory factory, ref ObjectDataBuilder mipsBuilder, bool relocsOnly)
        {
            int contextRegister = Id == ReadyToRunHelperId.DelegateCtor ? MipsRegA2 : MipsRegA0;

            int vtableSlot = 0;
            if (!relocsOnly)
            {
                vtableSlot = VirtualMethodSlotHelper.GetGenericDictionarySlot(factory, (TypeDesc)_dictionaryOwner);
            }

            int pointerSize = factory.Target.PointerSize;
            int slotOffset = EETypeNode.GetVTableOffset(pointerSize) + (vtableSlot * pointerSize);

            if (FitsSigned16(slotOffset))
            {
                EmitLw(ref mipsBuilder, contextRegister, contextRegister, slotOffset);
            }
            else
            {
                EmitAddImm32(ref mipsBuilder, MipsRegT9, contextRegister, slotOffset, MipsRegT8);
                EmitLw(ref mipsBuilder, contextRegister, MipsRegT9, 0);
            }
        }
    }
}
