using System.Runtime.InteropServices;

unsafe class Program
{
    [DllImport("libc", EntryPoint = "write")]
    private static extern int Write(int fd, byte* buffer, nuint count);

    static int Main()
    {
        const int length = 24;
        byte* ptr = stackalloc byte[length];
        ptr[0] = (byte)'H';
        ptr[1] = (byte)'e';
        ptr[2] = (byte)'l';
        ptr[3] = (byte)'l';
        ptr[4] = (byte)'o';
        ptr[5] = (byte)' ';
        ptr[6] = (byte)'M';
        ptr[7] = (byte)'I';
        ptr[8] = (byte)'P';
        ptr[9] = (byte)'S';
        ptr[10] = (byte)' ';
        ptr[11] = (byte)'B';
        ptr[12] = (byte)'E';
        ptr[13] = (byte)' ';
        ptr[14] = (byte)'N';
        ptr[15] = (byte)'a';
        ptr[16] = (byte)'t';
        ptr[17] = (byte)'i';
        ptr[18] = (byte)'v';
        ptr[19] = (byte)'e';
        ptr[20] = (byte)'A';
        ptr[21] = (byte)'O';
        ptr[22] = (byte)'T';
        ptr[23] = (byte)'\n';
        _ = Write(1, ptr, (nuint)length);
        return 0;
    }
}
