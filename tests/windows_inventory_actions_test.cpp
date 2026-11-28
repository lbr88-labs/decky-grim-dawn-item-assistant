#ifdef NDEBUG
#undef NDEBUG
#endif
#include "LiveActionAbi.h"
#include <Windows.h>
#include <cassert>
#include <cstdint>
#include <cstring>
#include <cwchar>
#include <initializer_list>
#include <iostream>
#include <string>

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
alignas(8) unsigned char itemBytes[0x700]={};
unsigned itemId=42,handlerId=0,dropCalls=0,destroyCalls=0,tab=1;
std::uintptr_t tabs[2]={},tabView[]={reinterpret_cast<std::uintptr_t>(tabs),reinterpret_cast<std::uintptr_t>(tabs+2),reinterpret_cast<std::uintptr_t>(tabs+2)};
int tableToken=0;
void* handlerTable=&tableToken;
bool validHandler=true,bindPlayer=true;
void* boundPlayer=nullptr;
unsigned FakeControllerId(void*){return 71;}
void Bind(void*,void* player){boundPlayer=bindPlayer?player:nullptr;}
void* Bound(void*){return boundPlayer;}
void* Controller(void*){assert(boundPlayer==playerBytes);return sacks;}
bool IsOpen(void*){return true;}
unsigned SelectedTab(void*){return tab;}
std::uintptr_t Tabs(void*){return reinterpret_cast<std::uintptr_t>(tabView);}
void* CreateHandler(void*,const void*){return validHandler?&handlerTable:reinterpret_cast<void*>(1);}
void SetId(void*,unsigned id){assert(boundPlayer==playerBytes);handlerId=id;}
unsigned GetId(void*){return handlerId;}
bool Drop(void*,unsigned destination){assert(destination==1&&handlerId==42);++dropCalls;return true;}
void Destroy(void* handler){assert(handler==&handlerTable);++destroyCalls;}
void* GDIA_ACTION_CALL ResolveExport(const wchar_t* module,const char* symbol){
    if(!module||!symbol||std::wcscmp(module,L"Game.dll"))return nullptr;
    if(std::strstr(symbol,"?SetPlayer@CursorHandler@"))return reinterpret_cast<void*>(&Bind);
    if(std::strstr(symbol,"?GetPlayer@CursorHandler@"))return reinterpret_cast<void*>(&Bound);
    if(std::strstr(symbol,"?GetPlayerCtrl@CursorHandler@"))return reinterpret_cast<void*>(&Controller);
    if(std::strstr(symbol,"?GetControllerId@Character@"))return reinterpret_cast<void*>(&FakeControllerId);
    if(std::strstr(symbol,"?IsTransferOpen@GameEngine@"))return reinterpret_cast<void*>(&IsOpen);
    if(std::strstr(symbol,"?GetSelectedTransferSackNumber@GameEngine@"))return reinterpret_cast<void*>(&SelectedTab);
    if(std::strstr(symbol,"?GetPlayerTransfer@GameEngine@"))return reinterpret_cast<void*>(&Tabs);
    if(std::strstr(symbol,"?CreatePrimaryCursorHandler@Item@"))return reinterpret_cast<void*>(&CreateHandler);
    if(std::strstr(symbol,"?SetId@CursorHandlerItemMove@"))return reinterpret_cast<void*>(&SetId);
    if(std::strstr(symbol,"?GetId@CursorHandlerItemMove@"))return reinterpret_cast<void*>(&GetId);
    if(std::strstr(symbol,"?QuickDropInTransfer@CursorHandlerItemMove@"))return reinterpret_cast<void*>(&Drop);
    if(std::strstr(symbol,"?DeleteThis@CursorHandler@"))return reinterpret_cast<void*>(&Destroy);
    if(!std::strcmp(symbol,"??_7CursorHandlerItemMove@GAME@@6B@"))return &tableToken;
    if(exposeDeposit&&!std::strcmp(symbol,"?DepositReagents@PlayerInventoryCtrl@GAME@@QEAAXXZ"))return reinterpret_cast<void*>(&NativeDeposit);
    if(!std::strcmp(symbol,"?GetMainPlayer@GameEngine@GAME@@QEBAPEAVPlayer@2@XZ"))return reinterpret_cast<void*>(&GetMainPlayer);
    if(!std::strcmp(symbol,"?IsGameLoading@GameEngine@GAME@@QEBA_NXZ"))return reinterpret_cast<void*>(&IsLoading);
    if(!std::strcmp(symbol,"?IsGameEngineOnline@GameEngine@GAME@@QEBA_NXZ"))return reinterpret_cast<void*>(&IsOnline);
    return nullptr;
}
void* GDIA_ACTION_CALL Player(){return cachedPlayerPresent?playerBytes:nullptr;}
void* GDIA_ACTION_CALL Engine(){return playerBytes;}
void* GDIA_ACTION_CALL Empty(){return nullptr;}
void* GDIA_ACTION_CALL ResolveObject(std::uint32_t id){if(id==71)return sacks;return id==itemId?itemBytes:nullptr;}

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
    // A stale primary sack pointer must be reported without raising an access violation.
    const auto* debug=Find(module,"inventory.debug_views");assert(debug);
    void* inaccessible=VirtualAlloc(nullptr,4096,MEM_RESERVE|MEM_COMMIT,PAGE_NOACCESS);assert(inaccessible);
    std::memcpy(playerBytes+0xda0,&inaccessible,sizeof inaccessible);
    assert(Invoke(debug,"{}",response,sizeof response)==1);
    assert(std::strstr(response,"\"primaryOk\":false"));
    assert(VirtualFree(inaccessible,0,MEM_RELEASE));ValidLayout();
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
    const std::uintptr_t view[]={reinterpret_cast<std::uintptr_t>(&itemId),reinterpret_cast<std::uintptr_t>(&itemId+1),reinterpret_cast<std::uintptr_t>(&itemId+1)};
    std::memcpy(playerBytes+0xd88,view,sizeof view);
    std::memcpy(itemBytes+0x538,&itemId,sizeof itemId);
    std::memcpy(itemBytes+0x540,"test",4);
    const std::uint64_t len=4,smallCap=15;
    std::memcpy(itemBytes+0x550,&len,8);std::memcpy(itemBytes+0x558,&smallCap,8);
    const unsigned stack=5;std::memcpy(itemBytes+0x6b0,&stack,4);
    assert(Invoke(Find(module,"inventory.snapshot"),"{}",response,sizeof response)==1);
    std::string snapshot=response;
    auto field=[&](const char* name){std::string key=std::string("\"")+name+"\":\"";auto at=snapshot.find(key);assert(at!=std::string::npos);at+=key.size();return snapshot.substr(at,snapshot.find('"',at)-at);};
    std::string payload="{\"target\":\"transfer\",\"itemId\":\""+field("itemId")+"\",\"fingerprint\":\""+field("fingerprint")+"\"}";
    const auto* transfer=Find(module,"item.quick_drop");
    validHandler=false;
    assert(Invoke(transfer,payload.c_str(),response)==0&&destroyCalls==0&&dropCalls==0);
    validHandler=true;tab=2;
    assert(Invoke(transfer,payload.c_str(),response)==0&&destroyCalls==0&&dropCalls==0);
    tab=1;bindPlayer=false;
    assert(Invoke(transfer,payload.c_str(),response)==0&&destroyCalls==1&&dropCalls==0);
    bindPlayer=true;
    assert(Invoke(transfer,payload.c_str(),response)==1&&destroyCalls==2&&dropCalls==1);
    module->shutdown();
    std::cout<<"windows inventory actions: all assertions passed\n";
}
