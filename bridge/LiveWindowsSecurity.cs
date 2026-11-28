using System.Runtime.InteropServices;
using System.Runtime.Versioning;
using System.Security.AccessControl;
using System.Security.Principal;
using Microsoft.Win32.SafeHandles;

namespace IAGrim.UI.Controller {
    /// <summary>Strict existing-object ACL contract shared with the native pump.</summary>
    [SupportedOSPlatform("windows")]
    internal static class LiveWindowsSecurity {
        internal static string CreationSddl(){
            using var identity=WindowsIdentity.GetCurrent();
            return "O:"+(identity.User??throw new IOException("IPC owner unavailable")).Value+"D:P(A;;FA;;;OW)";
        }
        [StructLayout(LayoutKind.Sequential)]private struct AttributeTag{public uint Attributes,Tag;}
        [DllImport("advapi32.dll",SetLastError=true)]private static extern uint GetSecurityInfo(SafeFileHandle handle,int type,uint information,out IntPtr owner,out IntPtr group,out IntPtr dacl,out IntPtr sacl,out IntPtr descriptor);
        [DllImport("advapi32.dll")]private static extern uint GetSecurityDescriptorLength(IntPtr descriptor);
        [DllImport("kernel32.dll")]private static extern IntPtr LocalFree(IntPtr value);
        [DllImport("kernel32.dll",SetLastError=true)]private static extern bool GetFileInformationByHandleEx(SafeFileHandle handle,int kind,out AttributeTag info,uint size);
        [DllImport("kernel32.dll")]private static extern uint GetFileType(SafeFileHandle handle);
        internal static void Require(SafeFileHandle handle,bool directory){
            if(handle.IsInvalid||GetFileType(handle)!=1||!GetFileInformationByHandleEx(handle,9,out var attributes,8)||
               (attributes.Attributes&0x400)!=0||((attributes.Attributes&0x10)!=0)!=directory)throw new IOException("Invalid IPC object type");
            if(GetSecurityInfo(handle,1,5,out _,out _,out _,out _,out var descriptor)!=0)throw new IOException("IPC ACL unavailable");
            try{
                uint length=GetSecurityDescriptorLength(descriptor);if(length==0||length>65536)throw new IOException("Invalid IPC ACL size");
                byte[] bytes=new byte[length];Marshal.Copy(descriptor,bytes,0,bytes.Length);var security=new RawSecurityDescriptor(bytes,0);
                using var identity=WindowsIdentity.GetCurrent();var owner=identity.User;
                if(owner==null||security.Owner!=owner||
                   (security.ControlFlags&(ControlFlags.DiscretionaryAclPresent|ControlFlags.DiscretionaryAclProtected))!=
                       (ControlFlags.DiscretionaryAclPresent|ControlFlags.DiscretionaryAclProtected)||
                   security.DiscretionaryAcl==null||security.DiscretionaryAcl.Count<1||security.DiscretionaryAcl.Count>4)throw new IOException("IPC owner/private DACL required");
                var ownerRights=new SecurityIdentifier("S-1-3-4");
                foreach(GenericAce entry in security.DiscretionaryAcl){
                    if(entry is not CommonAce ace||ace.AceType!=AceType.AccessAllowed||ace.IsCallback||ace.AceFlags!=AceFlags.None||ace.AccessMask==0||
                       (ace.SecurityIdentifier!=owner&&ace.SecurityIdentifier!=ownerRights))throw new IOException("IPC grants access outside its owner");
                }
            }finally{LocalFree(descriptor);}
        }
    }
}
