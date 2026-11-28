using System.Runtime.InteropServices;
using System.Runtime.Versioning;

internal static class SecurityFixtures {
    [DllImport("advapi32.dll",CharSet=CharSet.Unicode,SetLastError=true)]private static extern bool ConvertStringSecurityDescriptorToSecurityDescriptor(string text,uint revision,out IntPtr descriptor,out uint length);
    [DllImport("advapi32.dll",CharSet=CharSet.Unicode,SetLastError=true)]private static extern bool SetFileSecurity(string path,uint information,IntPtr descriptor);
    [DllImport("kernel32.dll")]private static extern IntPtr LocalFree(IntPtr value);
    [SupportedOSPlatform("windows")]
    internal static void MakePermissive(string path){
        if(!ConvertStringSecurityDescriptorToSecurityDescriptor("D:P(A;;FA;;;WD)",1,out var descriptor,out _))throw new Exception("Cannot create test ACL");
        try{if(!SetFileSecurity(path,0x80000004,descriptor))throw new Exception("Cannot apply test ACL");}finally{LocalFree(descriptor);}
    }
}
