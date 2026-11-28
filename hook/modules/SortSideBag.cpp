#include "LiveActionAbi.h"
#include "LiveInventoryReaderCore.h"
#include <windows.h>
#include <cstdio>

namespace {
using namespace gdia::live;
GdiaActionHostV1 host{};
template<class T> T resolve(const char* name) {
    return reinterpret_cast<T>(host.resolveExport(L"Game.dll",name));
}
struct Memory : InventoryMemory {
    bool Read(uintptr_t address,void* out,size_t bytes) override {
        SIZE_T read=0;
        return ReadProcessMemory(GetCurrentProcess(),reinterpret_cast<void*>(address),out,bytes,&read) && read==bytes;
    }
    uintptr_t Resolve(unsigned id) override { return reinterpret_cast<uintptr_t>(host.resolveObjectId(id)); }
};
bool members(uintptr_t map,std::set<unsigned>& ids) {
    Memory memory;
    uintptr_t head,root; size_t count;
    if(!InventoryRead(memory,map,head)||!InventoryRead(memory,map+8,count)||count>256||!InventoryRead(memory,head+8,root))return false;
    std::vector<uintptr_t> nodes{root};
    while(!nodes.empty()){
        auto node=nodes.back();nodes.pop_back();if(node==head)continue;
        uintptr_t left,right;unsigned id;
        if(ids.size()>=count||!InventoryRead(memory,node,left)||!InventoryRead(memory,node+16,right)||
           !InventoryRead(memory,node+28,id)||!id||!ids.insert(id).second)return false;
        nodes.push_back(left);nodes.push_back(right);
    }
    return ids.size()==count;
}
int sortBag(unsigned index,unsigned length,char* out,unsigned cap){
    if(length!=2||cap<64)return 0;
    auto player=host.player();
    auto controllerId=resolve<unsigned(*)(void*)>("?GetControllerId@Character@GAME@@QEBA?BIXZ");
    auto inventory=resolve<void*(*)(void*)>("?GetInventoryCtrl@ControllerPlayer@GAME@@QEAAAEAVPlayerInventoryCtrl@2@XZ");
    auto count=resolve<unsigned(*)(void*)>("?GetNumberOfSacks@PlayerInventoryCtrl@GAME@@QEBAIXZ");
    auto sack=resolve<void*(*)(void*,int)>("?GetSack@PlayerInventoryCtrl@GAME@@QEAAPEAVInventorySack@2@H@Z");
    auto contents=resolve<uintptr_t(*)(void*)>("?GetInventory@InventorySack@GAME@@QEBAAEBV?$map@IVRect@GAME@@@mem@@XZ");
    auto sort=resolve<bool(*)(void*,unsigned)>("?Sort@InventorySack@GAME@@QEAA_NI@Z");
    if(!player||!controllerId||!inventory||!count||!sack||!sort||!contents)return 0;
    auto ctrl=host.resolveObjectId(controllerId(player));if(!ctrl)return 0;
    auto bags=inventory(ctrl);if(!bags||count(bags)<=index)return 0;
    auto side=sack(bags,index);if(!side)return 0;
    std::set<unsigned> before,after;
    if(!members(contents(side),before))return 0;
    bool sorted=before.empty();
    for(unsigned mode=0;!sorted&&mode<4;++mode)sorted=sort(side,mode);
    if(!sorted||!members(contents(side),after)||after!=before)return 0;
    std::snprintf(out,cap,"{\"sorted\":true,\"itemsVerified\":%u}",unsigned(after.size()));return 1;
}
int GDIA_ACTION_CALL sortSide(const char*,unsigned n,char* out,unsigned cap){return sortBag(1,n,out,cap);}
int GDIA_ACTION_CALL sortSecond(const char*,unsigned n,char* out,unsigned cap){return sortBag(2,n,out,cap);}
const GdiaActionV1 actions[]={{"inventory.sort_side",sortSide},{"inventory.sort_second_side",sortSecond}};
const GdiaActionModuleV1 module={sizeof module,2,"sort-side-bag",2,actions,nullptr};
}
extern "C" __declspec(dllexport) const GdiaActionModuleV1* GDIA_ACTION_CALL GDIA_GetActionModuleV1(const GdiaActionHostV1* h){
    if(!h||h->abiVersion!=2||h->size!=sizeof host)return nullptr;
    host=*h;return &module;
}
