// Licensed to the .NET Foundation under one or more agreements.
// The .NET Foundation licenses this file to you under the MIT license.

using System.Runtime.CompilerServices;
using System.Runtime;

namespace System
{
    public static partial class Buffer
    {
        [MethodImpl(MethodImplOptions.AggressiveInlining)]
        private static unsafe void MemmoveInternal(byte* destination, byte* source, nuint byteCount)
        {
            RuntimeImports.RhMemmove(destination, source, byteCount);
        }

        [MethodImpl(MethodImplOptions.NoInlining)]
        internal static unsafe void MemmoveInternal(ref byte destination, ref byte source, nuint byteCount)
        {
            fixed (byte* pDest = &destination)
            fixed (byte* pSrc = &source)
            {
                RuntimeImports.RhMemmove(pDest, pSrc, byteCount);
            }
        }
    }
}
