#include "LiveReadPump.h"
#include <Windows.h>
#include <cassert>
#include <fstream>
#include <iostream>
gdia::live::Result LiveContextDispatch(const gdia::live::Request& request){
    gdia::live::Result result;if(request.verb==gdia::live::Verb::Discover){result.contextAvailable=true;result.inventoryAvailable=true;}
    else result.error=gdia::live::Error::NotReady;return result;
}
int main(){
    wchar_t temporary[MAX_PATH];assert(GetTempPathW(MAX_PATH,temporary));
    std::wstring root=std::wstring(temporary)+L"gdia-pump-"+std::to_wstring(GetCurrentProcessId());
    assert(CreateDirectoryW(root.c_str(),nullptr));
    for(auto child:{L"\\native",L"\\native\\requests",L"\\native\\responses"})assert(CreateDirectoryW((root+child).c_str(),nullptr));
    SetEnvironmentVariableW(L"GDIA_LIVE_INTEGRATION_ROOT",root.c_str());
    LiveReadPumpInitialize("22222222-2222-2222-2222-222222222222",{});
    gdia::live::WireRequest request={};std::memcpy(request.magic,"GDLIVE2",8);request.protocol=2;
    std::strcpy(request.requestId,"11111111-1111-1111-1111-111111111111");
    auto path=root+L"\\native\\requests\\11111111-1111-1111-1111-111111111111.bin";
    HANDLE file=CreateFileW(path.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);assert(file!=INVALID_HANDLE_VALUE);
    DWORD written=0;assert(WriteFile(file,&request,sizeof request,&written,nullptr)&&written==sizeof request);CloseHandle(file);
    LiveReadPumpPoll();LiveReadPumpTick("");LiveReadPumpPoll();
    auto response=root+L"\\native\\responses\\11111111-1111-1111-1111-111111111111.json";
    file=CreateFileW(response.c_str(),GENERIC_READ,0,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);assert(file!=INVALID_HANDLE_VALUE);
    char bytes[8192]={};DWORD read=0;assert(ReadFile(file,bytes,sizeof bytes-1,&read,nullptr));CloseHandle(file);
    assert(std::string(bytes,read).find("\"inventory\",\"available\":true")!=std::string::npos);
    DeleteFileW(response.c_str());DeleteFileW(path.c_str());
    for(auto child:{L"\\native\\requests",L"\\native\\responses",L"\\native",L""})assert(RemoveDirectoryW((root+child).c_str()));
    std::cout<<"Windows native pump: private request/response round trip passed\n";
}
