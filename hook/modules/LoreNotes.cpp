#include "LiveActionAbi.h"
#include "LiveCarriedItems.h"
#include <windows.h>
#include <cstdio>

namespace {
using namespace gdia::live;
GdiaActionHostV1 host{};
template<class T> T lookup(const char* name){return reinterpret_cast<T>(host.resolveExport(L"Game.dll",name));}
struct Memory: InventoryMemory {
    bool Read(uintptr_t a,void* p,size_t n) override {
        SIZE_T copied=0;return ReadProcessMemory(GetCurrentProcess(),(void*)a,p,n,&copied)&&copied==n;
    }
    uintptr_t Resolve(unsigned id) override {return (uintptr_t)host.resolveObjectId(id);}
};
struct RecordKey {const char* data;size_t padding,size,capacity;};
int GDIA_ACTION_CALL readNotes(const char*,unsigned length,char*out,unsigned capacity){
    if(length!=2||capacity<64)return 0;
    auto player=host.player();
    auto controllerId=lookup<unsigned(*)(void*)>("?GetControllerId@Character@GAME@@QEBA?BIXZ");
    auto inventory=lookup<void*(*)(void*)>("?GetInventoryCtrl@ControllerPlayer@GAME@@QEAAAEAVPlayerInventoryCtrl@2@XZ");
    auto count=lookup<unsigned(*)(void*)>("?GetNumberOfSacks@PlayerInventoryCtrl@GAME@@QEBAIXZ");
    auto sack=lookup<void*(*)(void*,int)>("?GetSack@PlayerInventoryCtrl@GAME@@QEAAPEAVInventorySack@2@H@Z");
    auto contains=lookup<bool(*)(void*,unsigned)>("?ContainsItem@InventorySack@GAME@@QEBA_NI@Z");
    auto known=lookup<unsigned(*)(void*,const RecordKey*)>("?GetItemInLoreCodex@Player@GAME@@QEBAIAEBV?$basic_string@DU?$char_traits@D@std@@V?$allocator@D@2@@std@@@Z");
    auto use=lookup<bool(*)(void*,unsigned,unsigned,bool)>("?UseItem@ControllerPlayer@GAME@@UEAA_NIW4ItemSource@2@_N@Z");
    auto allowed=lookup<bool(*)(void*,bool*)>("?AllowUse@ItemNote@GAME@@UEBA_NAEA_N@Z");
    auto table=lookup<uintptr_t>("??_7ItemNote@GAME@@6BObject@1@@");
    if(!player||!controllerId||!inventory||!count||!sack||!contains||!known||!use||!allowed||!table)return 0;
    auto ctrl=host.resolveObjectId(controllerId(player));if(!ctrl)return 0;
    auto bags=inventory(ctrl);if(!bags)return 0;
    auto bagCount=count(bags);if(!bagCount||bagCount>16)return 0;
    Memory memory;std::vector<InventoryItem> items;
    if(!CarriedItems(host,memory,items))return 0;
    unsigned learned=0,pending=0;
    for(const auto& item:items){
        uintptr_t vt=0;
        if(memory.Resolve(item.internalId)!=item.internalObject||!InventoryRead(memory,item.internalObject,vt)||vt!=table)continue;
        bool carried=false;
        for(unsigned i=0;i<bagCount;++i){
            auto bag=sack(bags,i);if(bag&&contains(bag,item.internalId)){carried=true;break;}
        }
        if(!carried||item.record.size()<16)continue;
        RecordKey key{item.record.c_str(),0,item.record.size(),item.record.size()};
        bool remove=false;
        if(known(player,&key)||!allowed((void*)item.internalObject,&remove))continue;
        if(use(ctrl,item.internalId,1,false)){
            if(known(player,&key))++learned;else {++pending;break;}
        }
    }
    std::snprintf(out,capacity,"{\"learned\":%u,\"pending\":%u}",learned,pending);return 1;
}
const GdiaActionV1 actions[]={{"inventory.read_notes",readNotes}};
const GdiaActionModuleV1 module={sizeof module,2,"lore-notes",1,actions,nullptr};
}
extern "C" __declspec(dllexport) const GdiaActionModuleV1* GDIA_ACTION_CALL GDIA_GetActionModuleV1(const GdiaActionHostV1* h){
    if(!h||h->size!=sizeof host||h->abiVersion!=2)return nullptr;
    host=*h;return &module;
}
