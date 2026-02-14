// Licensed to the .NET Foundation under one or more agreements.
// The .NET Foundation licenses this file to you under the MIT license.

using System;

using Internal.TypeSystem;

namespace ILCompiler.DependencyAnalysis
{
    public partial class ReadyToRunHelperNode
    {
        private const int MipsRegZero = 0;
        private const int MipsRegV0 = 2;
        private const int MipsRegA0 = 4;
        private const int MipsRegA1 = 5;
        private const int MipsRegA2 = 6;
        private const int MipsRegSp = 29;
        private const int MipsRegT8 = 24;
        private const int MipsRegT9 = 25;
        private const int MipsRegRa = 31;

        private static uint MipsEncodeR(uint rs, uint rt, uint rd, uint sa, uint funct)
            => (rs << 21) | (rt << 16) | (rd << 11) | (sa << 6) | funct;

        private static uint MipsEncodeI(uint opcode, uint rs, uint rt, short imm)
            => (opcode << 26) | (rs << 21) | (rt << 16) | (ushort)imm;

        private static void EmitMove(ref ObjectDataBuilder builder, int dstReg, int srcReg)
            => builder.EmitUInt(MipsEncodeR((uint)srcReg, MipsRegZero, (uint)dstReg, 0, 0x21)); // addu dst, src, zero

        private static void EmitAddiu(ref ObjectDataBuilder builder, int dstReg, int srcReg, int imm16)
            => builder.EmitUInt(MipsEncodeI(0x09, (uint)srcReg, (uint)dstReg, checked((short)imm16))); // addiu

        private static void EmitLw(ref ObjectDataBuilder builder, int dstReg, int baseReg, int imm16)
            => builder.EmitUInt(MipsEncodeI(0x23, (uint)baseReg, (uint)dstReg, checked((short)imm16))); // lw

        private static void EmitSw(ref ObjectDataBuilder builder, int srcReg, int baseReg, int imm16)
            => builder.EmitUInt(MipsEncodeI(0x2B, (uint)baseReg, (uint)srcReg, checked((short)imm16))); // sw

        private static void EmitAddu(ref ObjectDataBuilder builder, int dstReg, int lhsReg, int rhsReg)
            => builder.EmitUInt(MipsEncodeR((uint)lhsReg, (uint)rhsReg, (uint)dstReg, 0, 0x21)); // addu dst, lhs, rhs

        private static void EmitJalr(ref ObjectDataBuilder builder, int reg)
        {
            builder.EmitUInt(MipsEncodeR((uint)reg, MipsRegZero, MipsRegRa, 0, 0x09)); // jalr reg
            builder.EmitUInt(0); // nop (delay slot)
        }

        private static void EmitEnter(ref ObjectDataBuilder builder)
        {
            EmitAddiu(ref builder, MipsRegSp, MipsRegSp, -4);
            EmitSw(ref builder, MipsRegRa, MipsRegSp, 0);
        }

        private static void EmitReturn(ref ObjectDataBuilder builder)
        {
            EmitLw(ref builder, MipsRegRa, MipsRegSp, 0);
            builder.EmitUInt(MipsEncodeR((uint)MipsRegRa, MipsRegZero, MipsRegZero, 0, 0x08)); // jr ra
            EmitAddiu(ref builder, MipsRegSp, MipsRegSp, 4); // delay slot
        }

        private static void EmitLoadAddressFromLiteral(ref ObjectDataBuilder builder, int dstReg, ISymbolNode symbol, int delta = 0)
        {
            builder.EmitUInt(MipsEncodeI(0x01, MipsRegZero, 0x11, 2)); // bal +2 instructions
            builder.EmitUInt(0); // nop (delay slot)
            builder.EmitReloc(symbol, RelocType.IMAGE_REL_BASED_HIGHLOW, delta);
            EmitLw(ref builder, dstReg, MipsRegRa, 0);
        }

        private static void EmitCallHelper(ref ObjectDataBuilder builder, ISymbolNode helperSymbol)
        {
            EmitLoadAddressFromLiteral(ref builder, MipsRegT9, helperSymbol);
            EmitJalr(ref builder, MipsRegT9);
        }

        protected override void EmitCode(NodeFactory factory, ref ObjectDataBuilder mipsBuilder, bool relocsOnly)
        {
            switch (Id)
            {
                case ReadyToRunHelperId.GetNonGCStaticBase:
                    {
                        var target = (MetadataType)Target;
                        bool hasLazyStaticConstructor = factory.PreinitializationManager.HasLazyStaticConstructor(target);

                        EmitEnter(ref mipsBuilder);
                        if (!hasLazyStaticConstructor)
                        {
                            EmitLoadAddressFromLiteral(ref mipsBuilder, MipsRegV0, factory.TypeNonGCStaticsSymbol(target));
                            EmitReturn(ref mipsBuilder);
                            return;
                        }

                        EmitLoadAddressFromLiteral(ref mipsBuilder, MipsRegA1, factory.TypeNonGCStaticsSymbol(target));

                        int cctorContextSize = NonGCStaticsNode.GetClassConstructorContextSize(factory.Target);
                        EmitMove(ref mipsBuilder, MipsRegA0, MipsRegA1);
                        EmitAddiu(ref mipsBuilder, MipsRegA0, MipsRegA0, -cctorContextSize);

                        EmitCallHelper(ref mipsBuilder, factory.HelperEntrypoint(HelperEntrypoint.EnsureClassConstructorRunAndReturnNonGCStaticBase));
                        EmitReturn(ref mipsBuilder);
                        return;
                    }

                case ReadyToRunHelperId.GetGCStaticBase:
                    {
                        var target = (MetadataType)Target;
                        bool hasLazyStaticConstructor = factory.PreinitializationManager.HasLazyStaticConstructor(target);

                        EmitEnter(ref mipsBuilder);
                        if (!hasLazyStaticConstructor)
                        {
                            EmitLoadAddressFromLiteral(ref mipsBuilder, MipsRegV0, factory.TypeGCStaticsSymbol(target));
                            if (factory.Target.SupportsRelativePointers)
                            {
                                EmitMove(ref mipsBuilder, MipsRegA0, MipsRegV0);
                            }
                            EmitLw(ref mipsBuilder, MipsRegV0, MipsRegV0, 0);
                            if (factory.Target.SupportsRelativePointers)
                            {
                                EmitAddu(ref mipsBuilder, MipsRegV0, MipsRegV0, MipsRegA0);
                            }
                            EmitReturn(ref mipsBuilder);
                            return;
                        }

                        EmitLoadAddressFromLiteral(ref mipsBuilder, MipsRegA1, factory.TypeGCStaticsSymbol(target));
                        if (factory.Target.SupportsRelativePointers)
                        {
                            EmitMove(ref mipsBuilder, MipsRegV0, MipsRegA1);
                        }
                        EmitLw(ref mipsBuilder, MipsRegA1, MipsRegA1, 0);
                        if (factory.Target.SupportsRelativePointers)
                        {
                            EmitAddu(ref mipsBuilder, MipsRegA1, MipsRegA1, MipsRegV0);
                        }

                        int cctorContextSize = NonGCStaticsNode.GetClassConstructorContextSize(factory.Target);
                        EmitLoadAddressFromLiteral(ref mipsBuilder, MipsRegA0, factory.TypeNonGCStaticsSymbol(target), -cctorContextSize);

                        EmitCallHelper(ref mipsBuilder, factory.HelperEntrypoint(HelperEntrypoint.EnsureClassConstructorRunAndReturnGCStaticBase));
                        EmitReturn(ref mipsBuilder);
                        return;
                    }

                case ReadyToRunHelperId.GetThreadStaticBase:
                    {
                        var target = (MetadataType)Target;
                        var index = factory.TypeThreadStaticIndex(target);
                        if (index is TypeThreadStaticIndexNode ti && ti.IsInlined)
                        {
                            base.EmitCode(factory, ref mipsBuilder, relocsOnly);
                            return;
                        }

                        EmitEnter(ref mipsBuilder);
                        EmitLoadAddressFromLiteral(ref mipsBuilder, MipsRegA2, index);

                        EmitLw(ref mipsBuilder, MipsRegA0, MipsRegA2, 0);
                        EmitLw(ref mipsBuilder, MipsRegA1, MipsRegA2, factory.Target.PointerSize);

                        ISymbolNode helperEntrypoint;
                        if (factory.PreinitializationManager.HasLazyStaticConstructor(target))
                        {
                            int cctorContextSize = NonGCStaticsNode.GetClassConstructorContextSize(factory.Target);
                            EmitLoadAddressFromLiteral(ref mipsBuilder, MipsRegA2, factory.TypeNonGCStaticsSymbol(target), -cctorContextSize);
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
            }

            base.EmitCode(factory, ref mipsBuilder, relocsOnly);
        }
    }
}
