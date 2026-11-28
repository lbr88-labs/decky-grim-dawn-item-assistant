#include "LiveActionAbi.h"
#include <windows.h>
#include <cstdio>
#include <string>
#include "LiveCarriedItems.h"

namespace {
GdiaActionHostV1 host{};
using Address = uintptr_t;
struct Memory:gdia::live::InventoryMemory{
bool Read(uintptr_t a,void* o,size_t n)override{SIZE_T got=0;return ReadProcessMemory(GetCurrentProcess(),(void*)a,o,n,&got)&&got==n;}
uintptr_t Resolve(unsigned id)override{return (uintptr_t)host.resolveObjectId(id);}
};
std::string merchants;

template<typename T>
bool Read(Address address, T &result) {
    SIZE_T copied = 0;
    return ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<void*>(address),
                             &result, sizeof(result), &copied) && copied == sizeof(result);
}

// This build's GameEngine::CloseMarket clears each market page's open flag.
// Inspect every registered market, accepting only a single open market.
bool Visit(Address node, Address sentinel, unsigned &budget, unsigned &active) {
    if (node == sentinel) return true;
    if (!node || !budget) return false;
    --budget;
    Address left, right, market, begin, end;
    unsigned id;
    if (!Read(node,left) || !Read(node+16,right) || !Read(node+32,id) ||
        !Read(node+40,market) || !market || !Read(market+64,begin) ||
        !Read(market+72,end) || end<begin || (end-begin)%8 || end-begin>8192) return false;
    auto npc=host.resolveObjectId(id);
    auto table=host.resolveExport(L"Game.dll","??_7NpcMerchant@GAME@@6BObject@1@@");
    Address vt=0;
    std::string name;
    float distance=-1;
    if(npc && Read((Address)npc,vt) && vt==(Address)table) {
        auto getName=(Address(*)(void*))host.resolveExport(L"Game.dll","?GetMarketName@NpcMerchant@GAME@@QEBAAEBV?$basic_string@DU?$char_traits@D@std@@V?$allocator@D@2@@std@@XZ");
        auto dist=(float(*)(void*))host.resolveExport(L"Game.dll","?GetDistanceToPlayer@Npc@GAME@@QEBAMXZ");
        Memory memory;if(getName)gdia::live::InventoryString(memory,getName(npc),name);
        if(dist)distance=dist(npc);
    }
    if (name.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_/. ")!=std::string::npos)name.clear();
    if(!merchants.empty())merchants+=",";
    merchants+="["+std::to_string(id)+",\""+name+"\","+std::to_string(distance)+"]";
    return Visit(left,sentinel,budget,active) && Visit(right,sentinel,budget,active);
}

int GDIA_ACTION_CALL State(const char*, unsigned length, char* out, unsigned capacity) {
    if (length!=2 || capacity<96) return 0;
    Address engine=reinterpret_cast<Address>(host.gameEngine()), manager, tree, root;
    auto player=host.player();
    auto iron=reinterpret_cast<unsigned(*)(void*)>(host.resolveExport(L"Game.dll","?GetCurrentMoney@Character@GAME@@QEBA?BIXZ"));
    if (!engine || !player || !iron || !Read(engine+0x40f8,manager) || !manager ||
        !Read(manager+16,tree) || !tree || !Read(tree+8,root)) return 0;
    merchants.clear(); unsigned budget=256,active=0;
    if (!Visit(root,tree,budget,active)) return 0;
    if(merchants.size()+3>capacity)return 0;
    std::snprintf(out,capacity,"[%s]",merchants.c_str());
    return 1;
}
// Called after the client has verified the visible merchant and the targeted item.
int GDIA_ACTION_CALL Sell(const char* data,unsigned size,char* out,unsigned cap) {
    if(!data || size>1024 || cap<96)return 0;
    std::string payload(data,size);
    auto pos=payload.find("\"record\":\""); if(pos==std::string::npos)return 0;
    pos+=10;
    auto end=payload.find('"',pos); if(end==std::string::npos)return 0;
    std::string record=payload.substr(pos,end-pos);
    auto mid=payload.find("\"market\":");if(mid==std::string::npos)return 0;
    unsigned marketId=std::strtoul(payload.c_str()+mid+9,nullptr,10);
    auto npc=host.resolveObjectId(marketId);
    Address vt=0;
    if(!npc||!Read((Address)npc,vt)||vt!=(Address)host.resolveExport(L"Game.dll","??_7NpcMerchant@GAME@@6BObject@1@@"))return 0;
    auto dist=(float(*)(void*))host.resolveExport(L"Game.dll","?GetDistanceToPlayer@Npc@GAME@@QEBAMXZ");
    if(!dist||!(dist(npc)>=0&&dist(npc)<5))return 0;
    auto player=host.player(); auto engine=host.gameEngine();
    auto ctrlId=(unsigned(*)(void*))host.resolveExport(L"Game.dll","?GetControllerId@Character@GAME@@QEBA?BIXZ");
    auto inventory=(void*(*)(void*))host.resolveExport(L"Game.dll","?GetInventoryCtrl@ControllerPlayer@GAME@@QEAAAEAVPlayerInventoryCtrl@2@XZ");
    auto getSack=(void*(*)(void*,int))host.resolveExport(L"Game.dll","?GetSack@PlayerInventoryCtrl@GAME@@QEAAPEAVInventorySack@2@H@Z");
    auto contains=(bool(*)(void*,unsigned))host.resolveExport(L"Game.dll","?ContainsItem@InventorySack@GAME@@QEBA_NI@Z");
    auto sale=(bool(*)(void*,unsigned,unsigned,bool))host.resolveExport(L"Game.dll","?PlayerSaleRequest@GameEngine@GAME@@QEAA_NII_N@Z");
    if(!player||!engine||!ctrlId||!inventory||!getSack||!contains||!sale)return 0;
    auto ctrl=host.resolveObjectId(ctrlId(player));if(!ctrl)return 0;
    auto bags=inventory(ctrl);if(!bags)return 0;
    auto count=(unsigned(*)(void*))host.resolveExport(L"Game.dll","?GetNumberOfSacks@PlayerInventoryCtrl@GAME@@QEBAIXZ");
    if(!count)return 0;
    unsigned bagCount=count(bags);if(!bagCount || bagCount>16)return 0;
    Memory m;std::vector<gdia::live::InventoryItem> owned;
    if(!gdia::live::CarriedItems(host,m,owned))return 0;
    unsigned id=0;
    for(const auto& item:owned)if(item.record==record){
        if(payload.find("\"prefix\":\"")!=std::string::npos &&
           payload.find("\"prefix\":\""+item.prefix+"\"")==std::string::npos)continue;
        if(payload.find("\"suffix\":\"")!=std::string::npos &&
           payload.find("\"suffix\":\""+item.suffix+"\"")==std::string::npos)continue;
        if(id||item.stack!=1||!item.component.empty()||!item.augment.empty())return 0;
        unsigned matches=0;
        for(unsigned index=0;index<bagCount;++index){
            auto sack=getSack(bags,index);if(!sack)return 0;
            if(contains(sack,item.internalId))++matches;
        }
        if(matches!=1)return 0;
        id=item.internalId;
    }
    auto remove=(void(*)(void*,unsigned))host.resolveExport(L"Game.dll","?SendRemoveItemFromInventory@ControllerCharacter@GAME@@QEAAXI@Z");
    if(!id||!remove||!sale(engine,marketId,id,false))return 0;
    remove(ctrl,id);
    std::snprintf(out,cap,"{\"accepted\":true}");return 1;
}
const GdiaActionV1 actions[]={{"merchant.nearby",State},{"merchant.sell_carried",Sell}};
const GdiaActionModuleV1 module={sizeof module,2,"merchant-sales-v1",2,actions,nullptr};
}
extern "C" __declspec(dllexport) const GdiaActionModuleV1* GDIA_ACTION_CALL GDIA_GetActionModuleV1(const GdiaActionHostV1* h) {
    if (!h || h->abiVersion!=2 || h->size!=sizeof host) return nullptr;
    host=*h;
    return &module;
}
