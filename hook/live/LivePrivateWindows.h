#pragma once
#include <Windows.h>
#include <Aclapi.h>
#include <sddl.h>
#include <string>

namespace gdia { namespace live {
inline bool CurrentWindowsUser(BYTE* buffer,DWORD capacity){
    HANDLE token=nullptr;DWORD size=0;
    if(!OpenProcessToken(GetCurrentProcess(),TOKEN_QUERY,&token))return false;
    bool ok=GetTokenInformation(token,TokenUser,buffer,capacity,&size)!=FALSE;CloseHandle(token);return ok;
}
inline bool PrivateWindowsDescriptor(PSECURITY_DESCRIPTOR& descriptor){
    alignas(TOKEN_USER) BYTE bytes[1024];if(!CurrentWindowsUser(bytes,sizeof bytes))return false;
    LPWSTR sid=nullptr;if(!ConvertSidToStringSidW(reinterpret_cast<TOKEN_USER*>(bytes)->User.Sid,&sid))return false;
    std::wstring sddl=L"O:";sddl+=sid;sddl+=L"D:P(A;;FA;;;OW)";LocalFree(sid);
    return ConvertStringSecurityDescriptorToSecurityDescriptorW(sddl.c_str(),SDDL_REVISION_1,&descriptor,nullptr)!=FALSE;
}
// Closed IPC ACL policy: actual owner is this token's user; a protected DACL
// contains only explicit owner/OwnerRights allow ACEs. No inherited/broad grants.
inline bool PrivateWindowsHandle(HANDLE file,bool directory){
    BY_HANDLE_FILE_INFORMATION information={};
    if(file==INVALID_HANDLE_VALUE||GetFileType(file)!=FILE_TYPE_DISK||!GetFileInformationByHandle(file,&information)||
       (information.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT)||
       ((information.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY)!=0)!=directory)return false;
    alignas(TOKEN_USER) BYTE userBytes[1024];if(!CurrentWindowsUser(userBytes,sizeof userBytes))return false;
    auto user=reinterpret_cast<TOKEN_USER*>(userBytes)->User.Sid;
    PSID owner=nullptr;PACL dacl=nullptr;PSECURITY_DESCRIPTOR descriptor=nullptr;
    if(GetSecurityInfo(file,SE_FILE_OBJECT,OWNER_SECURITY_INFORMATION|DACL_SECURITY_INFORMATION,&owner,nullptr,&dacl,nullptr,&descriptor)!=ERROR_SUCCESS)return false;
    SECURITY_DESCRIPTOR_CONTROL control=0;DWORD revision=0;BYTE rights[SECURITY_MAX_SID_SIZE];DWORD rightsLength=sizeof rights;
    bool ok=owner&&IsValidSid(owner)&&EqualSid(owner,user)&&dacl&&IsValidAcl(dacl)&&dacl->AceCount>=1&&dacl->AceCount<=4&&
        GetSecurityDescriptorControl(descriptor,&control,&revision)&&(control&SE_DACL_PRESENT)&&(control&SE_DACL_PROTECTED)&&
        CreateWellKnownSid(WinCreatorOwnerRightsSid,nullptr,rights,&rightsLength);
    for(DWORD index=0;ok&&index<dacl->AceCount;++index){
        void* entry=nullptr;if(!GetAce(dacl,index,&entry)){ok=false;break;}
        auto ace=static_cast<ACCESS_ALLOWED_ACE*>(entry);auto sid=reinterpret_cast<PSID>(&ace->SidStart);
        ok=ace->Header.AceType==ACCESS_ALLOWED_ACE_TYPE&&ace->Header.AceFlags==0&&ace->Mask!=0&&
            IsValidSid(sid)&&(EqualSid(sid,user)||EqualSid(sid,rights));
    }
    LocalFree(descriptor);return ok;
}
inline bool PrivateWindowsDirectory(const std::wstring& path){
    HANDLE directory=CreateFileW(path.c_str(),READ_CONTROL|FILE_READ_ATTRIBUTES,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,
        nullptr,OPEN_EXISTING,FILE_FLAG_BACKUP_SEMANTICS|FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
    bool ok=PrivateWindowsHandle(directory,true);if(directory!=INVALID_HANDLE_VALUE)CloseHandle(directory);return ok;
}
// Module files are immutable-by-hash inputs inside a protected, owner-only
// directory. Wine does not reliably preserve SE_DACL_PROTECTED on regular
// files created from the Linux side, so require the current owner and a plain
// non-directory disk file here; the parent directory and SHA-256 remain the
// authorization boundary.
inline bool OwnedWindowsFile(HANDLE file){
    BY_HANDLE_FILE_INFORMATION information={};
    if(file==INVALID_HANDLE_VALUE||GetFileType(file)!=FILE_TYPE_DISK||!GetFileInformationByHandle(file,&information)||
       (information.dwFileAttributes&(FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_DIRECTORY)))return false;
    alignas(TOKEN_USER) BYTE userBytes[1024];if(!CurrentWindowsUser(userBytes,sizeof userBytes))return false;
    PSID owner=nullptr;PSECURITY_DESCRIPTOR descriptor=nullptr;
    if(GetSecurityInfo(file,SE_FILE_OBJECT,OWNER_SECURITY_INFORMATION,&owner,nullptr,nullptr,nullptr,&descriptor)!=ERROR_SUCCESS)return false;
    bool ok=owner&&IsValidSid(owner)&&EqualSid(owner,reinterpret_cast<TOKEN_USER*>(userBytes)->User.Sid);
    LocalFree(descriptor);return ok;
}
} }
