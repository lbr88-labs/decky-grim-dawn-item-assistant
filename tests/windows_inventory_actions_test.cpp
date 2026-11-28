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
bool cachedPlayerPresent=true;
bool loading=false;
bool online=true;
bool faultAfterEntry=false;
void* activePlayer=playerBytes;
unsigned invocations=0;
void* receivedController=nullptr;

void __fastcall NativeDeposit(void* controller){
    ++invocations;receivedController=controller;
    if(faultAfterEntry)RaiseException(0xe0000001,0,0,nullptr);
}
void* __fastcall GetMainPlayer(void*){return activePlayer;}
bool __fastcall IsLoading(void*){return loading;}
bool __fastcall IsOnline(void*){return online;}
void* GDIA_ACTION_CALL ResolveExport(const wchar_t* module,const char* symbol){
    if(!module||!symbol||std::wcscmp(module,L"Game.dll"))return nullptr;
    if(exposeDeposit&&!std::strcmp(symbol,"?DepositReagents@PlayerInventoryCtrl@GAME@@QEAAXXZ"))return reinterpret_cast<void*>(&NativeDeposit);
    if(!std::strcmp(symbol,"?GetMainPlayer@GameEngine@GAME@@QEBAPEAVPlayer@2@XZ"))return reinterpret_cast<void*>(&GetMainPlayer);
    if(!std::strcmp(symbol,"?IsGameLoading@GameEngine@GAME@@QEBA_NXZ"))return reinterpret_cast<void*>(&IsLoading);
    if(!std::strcmp(symbol,"?IsGameEngineOnline@GameEngine@GAME@@QEBA_NXZ"))return reinterpret_cast<void*>(&IsOnline);
    return nullptr;
}
void* GDIA_ACTION_CALL Player(){return cachedPlayerPresent?playerBytes:nullptr;}
void* GDIA_ACTION_CALL Engine(){return playerBytes;}
void* GDIA_ACTION_CALL Empty(){return nullptr;}
void* GDIA_ACTION_CALL ResolveObject(std::uint32_t){return nullptr;}

const GdiaActionV1* Find(const GdiaActionModuleV1* module,const char* name){
    for(unsigned index=0;index<module->actionCount;++index)if(!std::strcmp(module->actions[index].name,name))return &module->actions[index];
    return nullptr;
}
int Invoke(const GdiaActionV1* action,const char* payload,char* response,std::uint32_t capacity=128){
    if(response&&capacity)std::memset(response,0,capacity);return action->invoke(payload,static_cast<std::uint32_t>(std::strlen(payload)),response,capacity);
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
    GdiaActionHostV1 host={sizeof host,2,ResolveExport,Engine,Player,ResolveObject};
    const auto* module=GDIA_GetActionModuleV1(&host);assert(module);const auto* action=Find(module,"inventory.deposit_reagents");assert(action);
    char response[5000]={};ValidLayout();exposeDeposit=true;
    for(const char* invalid:{""," ","{ }","{\"all\":true}","null","[]"})assert(Invoke(action,invalid,response)==0&&invocations==0);
    char oversized[4098];std::memset(oversized,'x',4097);oversized[4097]=0;assert(Invoke(action,oversized,response)==0&&invocations==0);
    cachedPlayerPresent=false;assert(Invoke(action,"{}",response)==0&&invocations==0);cachedPlayerPresent=true;
    activePlayer=playerBytes+1;assert(Invoke(action,"{}",response)==0&&invocations==0);activePlayer=playerBytes;
    loading=true;assert(Invoke(action,"{}",response)==0&&invocations==0);loading=false;
    online=false;assert(Invoke(action,"{}",response)==0&&invocations==0);online=true;
    exposeDeposit=false;assert(Invoke(action,"{}",response)==0&&invocations==0);exposeDeposit=true;
    std::memset(playerBytes,0,sizeof playerBytes);assert(Invoke(action,"{}",response)==0&&invocations==0);ValidLayout();
    assert(Invoke(action,"{}",nullptr,0)==0&&invocations==0);
    assert(Invoke(action,"{}",response,16)==0&&invocations==0);
    faultAfterEntry=true;assert(Invoke(action,"{}",response)==2&&invocations==1);faultAfterEntry=false;
    assert(Invoke(action,"{}",response)==1);assert(invocations==2);
    assert(receivedController==playerBytes+0x4800);assert(!std::strcmp(response,"{\"invoked\":true}"));
    module->shutdown();
    std::cout<<"windows inventory actions: all assertions passed\n";
}
