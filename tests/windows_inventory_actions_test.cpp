#include "LiveActionAbi.h"
#include <Windows.h>
#include <cassert>
#include <cstdint>
#include <cstring>
#include <cwchar>
#include <initializer_list>
#include <iostream>

extern "C" const GdiaActionModuleV1* GDIA_ACTION_CALL GDIA_GetActionModuleV1(const GdiaActionHostV1*);

namespace {
unsigned char playerBytes[0x4900]={};
std::uintptr_t sacks[1]={};
bool exposeDeposit=false;
unsigned invocations=0;
void* receivedController=nullptr;

void __fastcall NativeDeposit(void* controller){++invocations;receivedController=controller;}
void* GDIA_ACTION_CALL ResolveExport(const wchar_t* module,const char* symbol){
    if(exposeDeposit&&module&&symbol&&!std::wcscmp(module,L"Game.dll")&&
       !std::strcmp(symbol,"?DepositReagents@PlayerInventoryCtrl@GAME@@QEAAXXZ"))return reinterpret_cast<void*>(&NativeDeposit);
    return nullptr;
}
void* GDIA_ACTION_CALL Player(){return playerBytes;}
void* GDIA_ACTION_CALL Empty(){return nullptr;}
void* GDIA_ACTION_CALL ResolveObject(std::uint32_t){return nullptr;}

const GdiaActionV1* Find(const GdiaActionModuleV1* module,const char* name){
    for(unsigned index=0;index<module->actionCount;++index)if(!std::strcmp(module->actions[index].name,name))return &module->actions[index];
    return nullptr;
}
int Invoke(const GdiaActionV1* action,const char* payload,char* response){
    std::memset(response,0,128);return action->invoke(payload,static_cast<std::uint32_t>(std::strlen(payload)),response,128);
}
void ValidLayout(){
    std::memset(playerBytes,0,sizeof playerBytes);sacks[0]=reinterpret_cast<std::uintptr_t>(playerBytes);
    const auto controller=reinterpret_cast<std::uintptr_t>(playerBytes)+0x4800;
    *reinterpret_cast<std::uintptr_t*>(controller+0x10)=reinterpret_cast<std::uintptr_t>(playerBytes);
    *reinterpret_cast<std::uintptr_t*>(controller+0x20)=reinterpret_cast<std::uintptr_t>(sacks);
    *reinterpret_cast<std::uintptr_t*>(controller+0x28)=reinterpret_cast<std::uintptr_t>(sacks+1);
    *reinterpret_cast<std::uintptr_t*>(controller+0x30)=reinterpret_cast<std::uintptr_t>(sacks+1);
}
}

int main(){
    GdiaActionHostV1 host={sizeof host,2,ResolveExport,Empty,Player,ResolveObject};
    const auto* module=GDIA_GetActionModuleV1(&host);assert(module);const auto* action=Find(module,"inventory.deposit_reagents");assert(action);
    char response[128]={};
    for(const char* invalid:{""," ","{ }","{\"all\":true}","null","[]"})assert(Invoke(action,invalid,response)==0&&invocations==0);
    assert(Invoke(action,"{}",response)==0&&invocations==0); // Missing export.
    exposeDeposit=true;assert(Invoke(action,"{}",response)==0&&invocations==0); // Invalid layout.
    ValidLayout();assert(Invoke(action,"{}",response)==1);assert(invocations==1);
    assert(receivedController==playerBytes+0x4800);assert(!std::strcmp(response,"{\"invoked\":true}"));
    module->shutdown();
    std::cout<<"windows inventory actions: all assertions passed\n";
}
