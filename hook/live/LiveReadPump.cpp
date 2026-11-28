#include "LiveReadPump.h"
#include "LiveContextReader.h"
#include "LivePrivateWindows.h"
#include <Windows.h>
#include <sddl.h>
#include <objbase.h>
#include <mutex>
#include <deque>
#include <atomic>
#include <cstdio>
namespace {
using namespace gdia::live;
std::wstring root,integrationRoot;
std::string sessionId,subscriptionId;
std::array<std::string,5> schemas;
std::mutex queueMutex;
std::deque<Request> incoming;
std::deque<std::pair<std::string,std::string>> outgoing;
std::atomic<bool> initialized(false);
std::string Id(){GUID value;if(CoCreateGuid(&value)!=S_OK)return {};char text[37];
    sprintf_s(text,"%08lx-%04x-%04x-%02x%02x-%02x%02x%02x%02x%02x%02x",value.Data1,value.Data2,value.Data3,
        value.Data4[0],value.Data4[1],value.Data4[2],value.Data4[3],value.Data4[4],value.Data4[5],value.Data4[6],value.Data4[7]);return text;}
std::wstring Wide(const std::string& value){return std::wstring(value.begin(),value.end());}
bool PlainPath(const std::wstring& path){
    for(std::size_t i=3;i<=path.size();++i)if(i==path.size()||path[i]==L'\\'||path[i]==L'/'){
        auto part=path.substr(0,i);DWORD flags=GetFileAttributesW(part.c_str());
        if(flags==INVALID_FILE_ATTRIBUTES||(flags&FILE_ATTRIBUTE_REPARSE_POINT))return false;
    }return true;
}
bool PrivateRoot(){
    for(const auto& path:{integrationRoot,integrationRoot+L"\\requests",integrationRoot+L"\\responses",root,root+L"\\requests",root+L"\\responses"})
        if(!PlainPath(path)||!PrivateWindowsDirectory(path))return false;
    return true;
}
bool WritePrivate(const std::wstring& path,const std::string& bytes){
    PSECURITY_DESCRIPTOR descriptor=nullptr;
    if(!PrivateWindowsDescriptor(descriptor))return false;
    SECURITY_ATTRIBUTES security={sizeof security,descriptor,FALSE};
    HANDLE file=CreateFileW(path.c_str(),GENERIC_WRITE|READ_CONTROL|FILE_READ_ATTRIBUTES,0,&security,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
    LocalFree(descriptor);if(file==INVALID_HANDLE_VALUE)return false;
    DWORD written=0;bool ok=PrivateWindowsHandle(file,false)&&WriteFile(file,bytes.data(),static_cast<DWORD>(bytes.size()),&written,nullptr)&&written==bytes.size()&&FlushFileBuffers(file);
    CloseHandle(file);if(!ok)DeleteFileW(path.c_str());return ok;
}
}
bool LiveReadPumpInitialize(const std::string& session,const std::array<std::string,5>& hashes){
    initialized.store(false,std::memory_order_release);
    wchar_t path[32768];DWORD size=GetEnvironmentVariableW(L"GDIA_LIVE_INTEGRATION_ROOT",path,32768);
    if(!size||size>=32768)return false;std::wstring candidate(path);
    if(candidate.size()<4||candidate[1]!=L':')return false;
    integrationRoot=candidate;root=candidate+L"\\native";if(!PrivateRoot())return false;
    sessionId=session;schemas=hashes;initialized.store(true,std::memory_order_release);return true;
}
void LiveReadPumpPoll(){
    if(!initialized.load(std::memory_order_acquire))return;
    if(!PrivateRoot()){initialized.store(false,std::memory_order_release);return;}
    std::deque<std::pair<std::string,std::string>> completed;
    {std::lock_guard<std::mutex> lock(queueMutex);completed.swap(outgoing);}
    for(const auto& response:completed){
        const auto destination=root+L"\\responses\\"+Wide(response.first)+L".json";
        const auto temporary=destination+L".tmp";
        if(WritePrivate(temporary,response.second)&&!MoveFileExW(temporary.c_str(),destination.c_str(),MOVEFILE_WRITE_THROUGH))DeleteFileW(temporary.c_str());
    }
    WIN32_FIND_DATAW entry;HANDLE find=FindFirstFileW((root+L"\\requests\\*.bin").c_str(),&entry);if(find==INVALID_HANDLE_VALUE)return;
    unsigned scanned=0;
    do{
        if(++scanned>16)break;
        if(entry.dwFileAttributes&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT)||entry.nFileSizeHigh||entry.nFileSizeLow!=sizeof(WireRequest))continue;
        std::wstring name(entry.cFileName);if(name.size()!=40)continue;
        std::string id;bool ascii=true;for(unsigned index=0;index<36;++index){if(name[index]>127){ascii=false;break;}id+=static_cast<char>(name[index]);}
        if(!ascii||!WireId(id.c_str()))continue;
        const auto path=root+L"\\requests\\"+name;
        HANDLE file=CreateFileW(path.c_str(),GENERIC_READ,0,nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr);if(file==INVALID_HANDLE_VALUE)continue;
        if(!PrivateWindowsHandle(file,false)){CloseHandle(file);continue;}
        BY_HANDLE_FILE_INFORMATION info={};WireRequest wire={};DWORD read=0;
        bool ok=GetFileInformationByHandle(file,&info)&&!(info.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT)&&
            !info.nFileSizeHigh&&info.nFileSizeLow==sizeof wire&&ReadFile(file,&wire,sizeof wire,&read,nullptr)&&read==sizeof wire;
        CloseHandle(file);Request request;
        if(ok&&DecodeWire(wire,sizeof wire,request)&&request.requestId==id){
            std::lock_guard<std::mutex> lock(queueMutex);
            if(incoming.size()+outgoing.size()<8){incoming.push_back(request);DeleteFileW(path.c_str());}
        }else DeleteFileW(path.c_str());
    }while(FindNextFileW(find,&entry));FindClose(find);
}
void LiveReadPumpTick(const std::string& characterId){
    if(!initialized.load(std::memory_order_acquire))return;
    // Never wait for worker filesystem activity on the game thread.
    std::unique_lock<std::mutex> lock(queueMutex,std::try_to_lock);if(!lock.owns_lock())return;
    for(unsigned count=0;count<2&&!incoming.empty()&&outgoing.size()<8;++count){
        Request request=incoming.front();incoming.pop_front();auto result=LiveContextDispatch(request);
        if(result.error==Error::None&&request.verb==Verb::Subscribe)subscriptionId=Id();
        auto response=EncodeWire(request,result,sessionId,characterId,schemas,Id(),subscriptionId);
        outgoing.push_back({request.requestId,response});
    }
}
