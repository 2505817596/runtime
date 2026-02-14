using System.Reflection.PortableExecutable;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;

if (args.Length != 1)
{
    Console.Error.WriteLine("Usage: CorelibIlPatch <System.Private.CoreLib.dll>");
    return 2;
}

var dllPath = args[0];
if (!File.Exists(dllPath))
{
    Console.Error.WriteLine($"MISSING: {dllPath}");
    return 2;
}

var bytes = File.ReadAllBytes(dllPath);
using var stream = new MemoryStream(bytes, writable: true);
using var pe = new PEReader(stream, PEStreamOptions.LeaveOpen);
var md = pe.GetMetadataReader();

var managedThreadIdType = FindType(md, "System.Threading", "ManagedThreadId");
var frozenMgrType = FindType(md, "Internal.Runtime", "FrozenObjectHeapManager");
var typeType = FindType(md, "System", "Type");
var runtimeTypeType = FindType(md, "System", "RuntimeType");
var runtimeImportsType = FindType(md, "System.Runtime", "RuntimeImports");
var spanType = FindType(md, "System", "Span`1");
var readOnlySpanType = FindType(md, "System", "ReadOnlySpan`1");
var stringType = FindType(md, "System", "String");
var argumentOutOfRangeType = FindType(md, "System", "ArgumentOutOfRangeException");
var nativeReaderType = FindType(md, "Internal.NativeFormat", "NativeReader");
var nativePrimitiveDecoderType = FindType(md, "Internal.NativeFormat", "NativePrimitiveDecoder");
var bitOperationsType = FindType(md, "System.Numerics", "BitOperations");
var castCacheType = FindType(md, "System.Runtime.CompilerServices", "CastCache");
var encoderReplacementFallbackType = FindType(md, "System.Text", "EncoderReplacementFallback");
var encoderFallbackType = FindType(md, "System.Text", "EncoderFallback");
var decoderReplacementFallbackType = FindType(md, "System.Text", "DecoderReplacementFallback");
var decoderFallbackType = FindType(md, "System.Text", "DecoderFallback");
if (managedThreadIdType.IsNil || frozenMgrType.IsNil || typeType.IsNil || runtimeTypeType.IsNil || runtimeImportsType.IsNil ||
    spanType.IsNil || readOnlySpanType.IsNil || stringType.IsNil || argumentOutOfRangeType.IsNil ||
    nativeReaderType.IsNil || nativePrimitiveDecoderType.IsNil || bitOperationsType.IsNil || castCacheType.IsNil ||
    encoderReplacementFallbackType.IsNil || encoderFallbackType.IsNil ||
    decoderReplacementFallbackType.IsNil || decoderFallbackType.IsNil)
{
    Console.Error.WriteLine("Required types not found in corelib.");
    return 1;
}

var nextThreadIdField = FindField(md, managedThreadIdType, "s_nextManagedThreadId");
var nextThreadIdFieldToken = nextThreadIdField.IsNil ? 0 : MetadataTokens.GetToken(nextThreadIdField);
var nativeThreadIdMethod = FindMethodByName(md, runtimeImportsType, "RhCurrentNativeThreadId");
var nativeThreadIdMethodToken = nativeThreadIdMethod.IsNil ? 0 : MetadataTokens.GetToken(nativeThreadIdMethod);
var encoderBaseCtor = FindMethod(md, encoderFallbackType, ".ctor", genericParamCount: 0, parameterCount: 0);
var encoderBaseCtorToken = encoderBaseCtor.IsNil ? 0 : MetadataTokens.GetToken(encoderBaseCtor);
var encoderDefaultField = FindField(md, encoderReplacementFallbackType, "_strDefault");
var encoderDefaultFieldToken = encoderDefaultField.IsNil ? 0 : MetadataTokens.GetToken(encoderDefaultField);
var decoderBaseCtor = FindMethod(md, decoderFallbackType, ".ctor", genericParamCount: 0, parameterCount: 0);
var decoderBaseCtorToken = decoderBaseCtor.IsNil ? 0 : MetadataTokens.GetToken(decoderBaseCtor);
var decoderDefaultField = FindField(md, decoderReplacementFallbackType, "_strDefault");
var decoderDefaultFieldToken = decoderDefaultField.IsNil ? 0 : MetadataTokens.GetToken(decoderDefaultField);
var runtimeTypeCtor = FindMethod(md, runtimeTypeType, ".ctor", genericParamCount: 0, parameterCount: 1);
var runtimeTypeCtorToken = runtimeTypeCtor.IsNil ? 0 : MetadataTokens.GetToken(runtimeTypeCtor);
var stringEmptyField = FindField(md, stringType, "Empty");
var stringEmptyFieldToken = stringEmptyField.IsNil ? 0 : MetadataTokens.GetToken(stringEmptyField);

if (Environment.GetEnvironmentVariable("CORELIB_PATCH_DUMP") == "1")
{
    DumpTypeMethods(md, pe.PEHeaders, encoderReplacementFallbackType, "System.Text.EncoderReplacementFallback");
    DumpTypeMethods(md, pe.PEHeaders, decoderReplacementFallbackType, "System.Text.DecoderReplacementFallback");
}

var patched = 0;
var patchGetTypeFromMethodTableSlow = IsPatchEnabled("CORELIB_PATCH_GETTYPE_SLOW", enabledByDefault: true);
var patchGetTypeFromMethodTableSlowAsNull = IsPatchEnabled("CORELIB_PATCH_GETTYPE_NULL", enabledByDefault: false);
var patchNativeFormatGuards = IsPatchEnabled("CORELIB_PATCH_NATIVEFORMAT_GUARDS", enabledByDefault: true);
var patchBitOperations = IsPatchEnabled("CORELIB_PATCH_BITOPS", enabledByDefault: true);
var patchCastCache = IsPatchEnabled("CORELIB_PATCH_CASTCACHE", enabledByDefault: true);

var allocateId = FindMethod(md, managedThreadIdType, "AllocateId", genericParamCount: 0, parameterCount: 0);
var recycleId = FindMethod(md, managedThreadIdType, "RecycleId", genericParamCount: 0, parameterCount: 1);
var tryAllocGeneric = FindMethod(md, frozenMgrType, "TryAllocateObject", genericParamCount: 1, parameterCount: 0);
var tryAllocPrivate = FindMethod(md, frozenMgrType, "TryAllocateObject", genericParamCount: 0, parameterCount: 2);

if (!allocateId.IsNil)
{
    var il = nextThreadIdFieldToken != 0
        ? BuildAllocateIdPatch(nextThreadIdFieldToken)
        : nativeThreadIdMethodToken != 0
            ? BuildAllocateIdFromNativeThreadId(nativeThreadIdMethodToken)
            : new byte[] { 0x17, 0x2A };
    if (PatchMethodBody(bytes, pe.PEHeaders, md.GetMethodDefinition(allocateId), il))
    {
        Console.WriteLine("Patched: System.Threading.ManagedThreadId.AllocateId");
        patched++;
    }
}

if (!recycleId.IsNil && PatchMethodBody(bytes, pe.PEHeaders, md.GetMethodDefinition(recycleId), new byte[] { 0x2A }))
{
    Console.WriteLine("Patched: System.Threading.ManagedThreadId.RecycleId");
    patched++;
}
else
{
    Console.WriteLine("Skip: System.Threading.ManagedThreadId.RecycleId");
}

if (!tryAllocGeneric.IsNil && PatchMethodBody(bytes, pe.PEHeaders, md.GetMethodDefinition(tryAllocGeneric), new byte[] { 0x14, 0x2A }))
{
    Console.WriteLine("Patched: Internal.Runtime.FrozenObjectHeapManager.TryAllocateObject<T>");
    patched++;
}

if (!tryAllocPrivate.IsNil && PatchMethodBody(bytes, pe.PEHeaders, md.GetMethodDefinition(tryAllocPrivate), new byte[] { 0x14, 0x2A }))
{
    Console.WriteLine("Patched: Internal.Runtime.FrozenObjectHeapManager.TryAllocateObject");
    patched++;
}
else
{
    Console.WriteLine("Skip: Internal.Runtime.FrozenObjectHeapManager.TryAllocateObject");
}

var getTypeFromMethodTableSlow = FindMethodByName(md, typeType, "GetTypeFromMethodTableSlow");
if (patchGetTypeFromMethodTableSlow &&
    !getTypeFromMethodTableSlow.IsNil &&
    PatchMethodBody(
        bytes,
        pe.PEHeaders,
        md.GetMethodDefinition(getTypeFromMethodTableSlow),
        patchGetTypeFromMethodTableSlowAsNull ? BuildReturnNullPatch() : BuildGetTypeFromMethodTableSlowPatch(runtimeTypeCtorToken)))
{
    Console.WriteLine("Patched: System.Type.GetTypeFromMethodTableSlow");
    patched++;
}
else
{
    Console.WriteLine("Skip: System.Type.GetTypeFromMethodTableSlow");
}

var encoderCtorString = FindMethod(md, encoderReplacementFallbackType, ".ctor", genericParamCount: 0, parameterCount: 1);
if (!encoderCtorString.IsNil && encoderBaseCtorToken != 0 && encoderDefaultFieldToken != 0 &&
    PatchMethodBody(bytes, pe.PEHeaders, md.GetMethodDefinition(encoderCtorString), BuildStringCtorAssignPatch(encoderBaseCtorToken, encoderDefaultFieldToken)))
{
    Console.WriteLine("Patched: System.Text.EncoderReplacementFallback..ctor(string)");
    patched++;
}
else
{
    Console.WriteLine("Skip: System.Text.EncoderReplacementFallback..ctor(string)");
}

var decoderCtorString = FindMethod(md, decoderReplacementFallbackType, ".ctor", genericParamCount: 0, parameterCount: 1);
if (!decoderCtorString.IsNil && decoderBaseCtorToken != 0 && decoderDefaultFieldToken != 0 &&
    PatchMethodBody(bytes, pe.PEHeaders, md.GetMethodDefinition(decoderCtorString), BuildStringCtorAssignPatch(decoderBaseCtorToken, decoderDefaultFieldToken)))
{
    Console.WriteLine("Patched: System.Text.DecoderReplacementFallback..ctor(string)");
    patched++;
}
else
{
    Console.WriteLine("Skip: System.Text.DecoderReplacementFallback..ctor(string)");
}

var spanToString = FindMethod(md, spanType, "ToString", genericParamCount: 0, parameterCount: 0);
if (!spanToString.IsNil && stringEmptyFieldToken != 0 &&
    PatchMethodBody(bytes, pe.PEHeaders, md.GetMethodDefinition(spanToString), BuildReturnStringEmptyPatch(stringEmptyFieldToken)))
{
    Console.WriteLine("Patched: System.Span`1.ToString");
    patched++;
}
else
{
    Console.WriteLine("Skip: System.Span`1.ToString");
}

var readOnlySpanToString = FindMethod(md, readOnlySpanType, "ToString", genericParamCount: 0, parameterCount: 0);
if (!readOnlySpanToString.IsNil && stringEmptyFieldToken != 0 &&
    PatchMethodBody(bytes, pe.PEHeaders, md.GetMethodDefinition(readOnlySpanToString), BuildReturnStringEmptyPatch(stringEmptyFieldToken)))
{
    Console.WriteLine("Patched: System.ReadOnlySpan`1.ToString");
    patched++;
}
else
{
    Console.WriteLine("Skip: System.ReadOnlySpan`1.ToString");
}

PatchNoOpVoidMethod(md, pe.PEHeaders, bytes, argumentOutOfRangeType, "ThrowNegative", genericParamCount: 1, parameterCount: 2, "System.ArgumentOutOfRangeException.ThrowNegative<T>", ref patched);
PatchNoOpVoidMethod(md, pe.PEHeaders, bytes, argumentOutOfRangeType, "ThrowNegativeOrZero", genericParamCount: 1, parameterCount: 2, "System.ArgumentOutOfRangeException.ThrowNegativeOrZero<T>", ref patched);
if (patchNativeFormatGuards)
{
    PatchNoOpVoidMethod(md, pe.PEHeaders, bytes, nativeReaderType, "ThrowBadImageFormatException", genericParamCount: 0, parameterCount: 0, "Internal.NativeFormat.NativeReader.ThrowBadImageFormatException", ref patched);
    PatchNoOpVoidMethod(md, pe.PEHeaders, bytes, nativePrimitiveDecoderType, "ThrowBadImageFormatException", genericParamCount: 0, parameterCount: 0, "Internal.NativeFormat.NativePrimitiveDecoder.ThrowBadImageFormatException", ref patched);
    PatchReturnArg1Method(md, pe.PEHeaders, bytes, nativeReaderType, "EnsureOffsetInRange", genericParamCount: 0, parameterCount: 2, "Internal.NativeFormat.NativeReader.EnsureOffsetInRange", ref patched);
}
else
{
    Console.WriteLine("Skip: Internal.NativeFormat guard patches (disabled)");
}

if (patchBitOperations)
{
    PatchAllMethodsByName(md, pe.PEHeaders, bytes, bitOperationsType, "RotateLeft", genericParamCount: 0, parameterCount: 2, new byte[] { 0x02, 0x2A }, "System.Numerics.BitOperations.RotateLeft", ref patched);
    PatchAllMethodsByName(md, pe.PEHeaders, bytes, bitOperationsType, "RotateRight", genericParamCount: 0, parameterCount: 2, new byte[] { 0x02, 0x2A }, "System.Numerics.BitOperations.RotateRight", ref patched);
}
else
{
    Console.WriteLine("Skip: System.Numerics.BitOperations patches (disabled)");
}

if (patchCastCache)
{
    PatchMethodWithIl(md, pe.PEHeaders, bytes, castCacheType, "TryGet", genericParamCount: 0, parameterCount: 2, new byte[] { 0x18, 0x2A }, "System.Runtime.CompilerServices.CastCache.TryGet", ref patched);
    PatchMethodWithIl(md, pe.PEHeaders, bytes, castCacheType, "TryGet", genericParamCount: 0, parameterCount: 3, new byte[] { 0x18, 0x2A }, "System.Runtime.CompilerServices.CastCache.TryGet(static)", ref patched);
    PatchNoOpVoidMethod(md, pe.PEHeaders, bytes, castCacheType, "TrySet", genericParamCount: 0, parameterCount: 3, "System.Runtime.CompilerServices.CastCache.TrySet", ref patched);
}
else
{
    Console.WriteLine("Skip: System.Runtime.CompilerServices.CastCache patches (disabled)");
}

if (patched == 0)
{
    Console.Error.WriteLine("No methods patched.");
    return 1;
}

File.WriteAllBytes(dllPath, bytes);
Console.WriteLine($"Patched {patched} methods in {dllPath}");
return 0;

static byte[] BuildAllocateIdPatch(int fieldToken)
{
    var il = new List<byte>(15);
    il.Add(0x7E);
    il.AddRange(BitConverter.GetBytes(fieldToken));
    il.Add(0x17);
    il.Add(0x58);
    il.Add(0x25);
    il.Add(0x80);
    il.AddRange(BitConverter.GetBytes(fieldToken));
    il.Add(0x2A);
    return il.ToArray();
}

static byte[] BuildAllocateIdFromNativeThreadId(int methodToken)
{
    var il = new List<byte>(7);
    il.Add(0x28);
    il.AddRange(BitConverter.GetBytes(methodToken));
    il.Add(0x69);
    il.Add(0x2A);
    return il.ToArray();
}

static byte[] BuildStringCtorAssignPatch(int baseCtorToken, int defaultFieldToken)
{
    var il = new List<byte>(14);
    il.Add(0x02);
    il.Add(0x28);
    il.AddRange(BitConverter.GetBytes(baseCtorToken));
    il.Add(0x02);
    il.Add(0x03);
    il.Add(0x7D);
    il.AddRange(BitConverter.GetBytes(defaultFieldToken));
    il.Add(0x2A);
    return il.ToArray();
}

static byte[] BuildGetTypeFromMethodTableSlowPatch(int runtimeTypeCtorToken)
{
    if (runtimeTypeCtorToken == 0)
    {
        return BuildReturnNullPatch();
    }

    var il = new List<byte>(7);
    il.Add(0x02);
    il.Add(0x73);
    il.AddRange(BitConverter.GetBytes(runtimeTypeCtorToken));
    il.Add(0x2A);
    return il.ToArray();
}

static byte[] BuildReturnNullPatch()
{
    return new byte[] { 0x14, 0x2A };
}

static byte[] BuildReturnStringEmptyPatch(int stringEmptyFieldToken)
{
    var il = new List<byte>(6);
    il.Add(0x7E);
    il.AddRange(BitConverter.GetBytes(stringEmptyFieldToken));
    il.Add(0x2A);
    return il.ToArray();
}

static bool IsPatchEnabled(string envVar, bool enabledByDefault)
{
    var value = Environment.GetEnvironmentVariable(envVar);
    if (string.IsNullOrWhiteSpace(value))
    {
        return enabledByDefault;
    }

    value = value.Trim();
    if (value == "1" || value.Equals("true", StringComparison.OrdinalIgnoreCase))
    {
        return true;
    }

    if (value == "0" || value.Equals("false", StringComparison.OrdinalIgnoreCase))
    {
        return false;
    }

    return enabledByDefault;
}

static void PatchNoOpVoidMethod(
    MetadataReader md,
    PEHeaders headers,
    byte[] fileBytes,
    TypeDefinitionHandle typeHandle,
    string methodName,
    int genericParamCount,
    int parameterCount,
    string displayName,
    ref int patchedCount)
{
    var method = FindMethod(md, typeHandle, methodName, genericParamCount, parameterCount);
    if (!method.IsNil && PatchMethodBody(fileBytes, headers, md.GetMethodDefinition(method), new byte[] { 0x2A }))
    {
        Console.WriteLine($"Patched: {displayName}");
        patchedCount++;
    }
    else
    {
        Console.WriteLine($"Skip: {displayName}");
    }
}

static void PatchReturnArg1Method(
    MetadataReader md,
    PEHeaders headers,
    byte[] fileBytes,
    TypeDefinitionHandle typeHandle,
    string methodName,
    int genericParamCount,
    int parameterCount,
    string displayName,
    ref int patchedCount)
{
    var method = FindMethod(md, typeHandle, methodName, genericParamCount, parameterCount);
    if (!method.IsNil && PatchMethodBody(fileBytes, headers, md.GetMethodDefinition(method), new byte[] { 0x03, 0x2A }))
    {
        Console.WriteLine($"Patched: {displayName}");
        patchedCount++;
    }
    else
    {
        Console.WriteLine($"Skip: {displayName}");
    }
}

static void PatchAllMethodsByName(
    MetadataReader md,
    PEHeaders headers,
    byte[] fileBytes,
    TypeDefinitionHandle typeHandle,
    string methodName,
    int genericParamCount,
    int parameterCount,
    ReadOnlySpan<byte> ilBytes,
    string displayName,
    ref int patchedCount)
{
    var type = md.GetTypeDefinition(typeHandle);
    var patchedLocal = 0;
    foreach (var methodHandle in type.GetMethods())
    {
        var method = md.GetMethodDefinition(methodHandle);
        if (md.GetString(method.Name) != methodName)
        {
            continue;
        }

        if (Count(method.GetGenericParameters()) != genericParamCount || CountMethodParameters(md, method) != parameterCount)
        {
            continue;
        }

        if (PatchMethodBody(fileBytes, headers, method, ilBytes))
        {
            patchedLocal++;
            patchedCount++;
        }
    }

    if (patchedLocal > 0)
    {
        Console.WriteLine($"Patched: {displayName} ({patchedLocal})");
    }
    else
    {
        Console.WriteLine($"Skip: {displayName}");
    }
}

static void PatchMethodWithIl(
    MetadataReader md,
    PEHeaders headers,
    byte[] fileBytes,
    TypeDefinitionHandle typeHandle,
    string methodName,
    int genericParamCount,
    int parameterCount,
    ReadOnlySpan<byte> ilBytes,
    string displayName,
    ref int patchedCount)
{
    var method = FindMethod(md, typeHandle, methodName, genericParamCount, parameterCount);
    if (!method.IsNil && PatchMethodBody(fileBytes, headers, md.GetMethodDefinition(method), ilBytes))
    {
        Console.WriteLine($"Patched: {displayName}");
        patchedCount++;
    }
    else
    {
        Console.WriteLine($"Skip: {displayName}");
    }
}

static TypeDefinitionHandle FindType(MetadataReader md, string ns, string name)
{
    foreach (var handle in md.TypeDefinitions)
    {
        var type = md.GetTypeDefinition(handle);
        if (md.GetString(type.Namespace) == ns && md.GetString(type.Name) == name)
        {
            return handle;
        }
    }

    return default;
}

static FieldDefinitionHandle FindField(MetadataReader md, TypeDefinitionHandle typeHandle, string fieldName)
{
    var type = md.GetTypeDefinition(typeHandle);
    foreach (var fieldHandle in type.GetFields())
    {
        var field = md.GetFieldDefinition(fieldHandle);
        if (md.GetString(field.Name) == fieldName)
        {
            return fieldHandle;
        }
    }

    return default;
}

static MethodDefinitionHandle FindMethod(
    MetadataReader md,
    TypeDefinitionHandle typeHandle,
    string methodName,
    int genericParamCount,
    int parameterCount)
{
    var type = md.GetTypeDefinition(typeHandle);
    foreach (var methodHandle in type.GetMethods())
    {
        var method = md.GetMethodDefinition(methodHandle);
        if (md.GetString(method.Name) != methodName)
        {
            continue;
        }

        var gpCount = Count(method.GetGenericParameters());
        var paramCount = CountMethodParameters(md, method);
        if (gpCount == genericParamCount && paramCount == parameterCount)
        {
            return methodHandle;
        }
    }

    return default;
}

static MethodDefinitionHandle FindMethodByName(
    MetadataReader md,
    TypeDefinitionHandle typeHandle,
    string methodName)
{
    var type = md.GetTypeDefinition(typeHandle);
    foreach (var methodHandle in type.GetMethods())
    {
        var method = md.GetMethodDefinition(methodHandle);
        if (md.GetString(method.Name) == methodName)
        {
            return methodHandle;
        }
    }

    return default;
}

static int CountMethodParameters(MetadataReader md, MethodDefinition method)
{
    var reader = md.GetBlobReader(method.Signature);
    var header = reader.ReadSignatureHeader();
    if (header.IsGeneric)
    {
        _ = reader.ReadCompressedInteger();
    }

    return reader.ReadCompressedInteger();
}

static int Count<T>(IEnumerable<T> source)
{
    var count = 0;
    foreach (var _ in source)
    {
        count++;
    }

    return count;
}

static bool PatchMethodBody(byte[] fileBytes, PEHeaders headers, MethodDefinition method, ReadOnlySpan<byte> newIl)
{
    if (method.RelativeVirtualAddress == 0)
    {
        return false;
    }

    var methodOffset = RvaToOffset(headers, method.RelativeVirtualAddress);
    if (methodOffset < 0)
    {
        return false;
    }

    var first = fileBytes[methodOffset];
    int ilOffset;
    int codeSize;

    if ((first & 0x3) == 0x2)
    {
        codeSize = first >> 2;
        ilOffset = methodOffset + 1;
    }
    else if ((first & 0x3) == 0x3)
    {
        var flagsAndSize = BitConverter.ToUInt16(fileBytes, methodOffset);
        var headerSizeDwords = (flagsAndSize >> 12) & 0xF;
        ilOffset = methodOffset + (headerSizeDwords * 4);
        codeSize = BitConverter.ToInt32(fileBytes, methodOffset + 4);
    }
    else
    {
        return false;
    }

    if (newIl.Length > codeSize)
    {
        return false;
    }

    newIl.CopyTo(fileBytes.AsSpan(ilOffset, newIl.Length));
    fileBytes.AsSpan(ilOffset + newIl.Length, codeSize - newIl.Length).Fill(0x00);
    return true;
}

static void DumpTypeMethods(MetadataReader md, PEHeaders headers, TypeDefinitionHandle typeHandle, string displayName)
{
    Console.WriteLine($"Methods for {displayName}:");
    var type = md.GetTypeDefinition(typeHandle);
    foreach (var methodHandle in type.GetMethods())
    {
        var method = md.GetMethodDefinition(methodHandle);
        var name = md.GetString(method.Name);
        var paramCount = CountMethodParameters(md, method);
        var gpCount = Count(method.GetGenericParameters());
        var token = MetadataTokens.GetToken(methodHandle);
        var sizeText = "rva=0";
        if (method.RelativeVirtualAddress != 0)
        {
            var methodOffset = RvaToOffset(headers, method.RelativeVirtualAddress);
            if (methodOffset >= 0)
            {
                sizeText = $"rva=0x{method.RelativeVirtualAddress:x} off=0x{methodOffset:x}";
            }
        }

        Console.WriteLine($"  {name} gp={gpCount} params={paramCount} token=0x{token:x8} {sizeText}");
    }
}

static int RvaToOffset(PEHeaders headers, int rva)
{
    foreach (var section in headers.SectionHeaders)
    {
        var start = section.VirtualAddress;
        var end = start + Math.Max(section.VirtualSize, section.SizeOfRawData);
        if (rva >= start && rva < end)
        {
            return (rva - start) + section.PointerToRawData;
        }
    }

    return -1;
}
