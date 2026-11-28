#pragma once
#include "LiveActionAbi.h"
#include "LiveInventoryReaderCore.h"

namespace gdia::live {
inline bool CarriedItems(const GdiaActionHostV1& host,InventoryMemory& memory,std::vector<InventoryItem>& output) {
    auto player=host.player();if(!player)return false;
    auto lookup=[&](const char* s){return host.resolveExport(L"Game.dll",s);};
    auto id=(unsigned(*)(void*))lookup("?GetControllerId@Character@GAME@@QEBA?BIXZ");
    auto inventory=(void*(*)(void*))lookup("?GetInventoryCtrl@ControllerPlayer@GAME@@QEAAAEAVPlayerInventoryCtrl@2@XZ");
    auto count=(unsigned(*)(void*))lookup("?GetNumberOfSacks@PlayerInventoryCtrl@GAME@@QEBAIXZ");
    auto sack=(void*(*)(void*,int))lookup("?GetSack@PlayerInventoryCtrl@GAME@@QEAAPEAVInventorySack@2@H@Z");
    auto contents=(uintptr_t(*)(void*))lookup("?GetInventory@InventorySack@GAME@@QEBAAEBV?$map@IVRect@GAME@@@mem@@XZ");
    if(!id||!inventory||!count||!sack||!contents)return false;
    auto controller=host.resolveObjectId(id(player));if(!controller)return false;
    auto bags=inventory(controller);if(!bags)return false;
    auto num=count(bags);if(!num||num>16)return false;
    std::map<unsigned,InventoryItem> found;
    for(unsigned i=0;i<num;++i){
        auto bag=sack(bags,i);if(!bag)return false;
        auto map=contents(bag);uintptr_t head,root;size_t size;
        if(!InventoryRead(memory,map,head)||!InventoryRead(memory,map+8,size)||size>256||!InventoryRead(memory,head+8,root))return false;
        std::vector<uintptr_t> queue{root};size_t visited=0;
        while(!queue.empty()){
            auto node=queue.back();queue.pop_back();if(node==head)continue;
            uintptr_t left,right;InventoryItem entry;
            if(++visited>size||!InventoryRead(memory,node,left)||!InventoryRead(memory,node+16,right)||
               !InventoryRead(memory,node+28,entry.internalId)||!entry.internalId)return false;
            float x,y;
            if(!InventoryRead(memory,node+32,x)||!InventoryRead(memory,node+36,y)||
               !(x>=0&&x<1024&&y>=0&&y<1024))return false;
            entry.bag=i;entry.x=unsigned(x);entry.y=unsigned(y);
            if(!found.emplace(entry.internalId,entry).second)return false;
            queue.push_back(left);queue.push_back(right);
        }
        if(visited!=size)return false;
    }
    std::vector<InventoryItem> resolved;
    for(const auto& entry:found){
        std::vector<InventoryItem> one;
        std::map<unsigned,InventoryItem> single{entry};
        if(ResolveInventoryItems(memory,single,one)){
            resolved.push_back(std::move(one.front()));continue;
        }
        // A consumed lore object can remain in its bag with a zero count until the game removes it.
        auto object=memory.Resolve(entry.first);unsigned id=0,stack=1;std::string record;
        if(!object||!InventoryRead(memory,object+0x538,id)||id!=entry.first||
           !InventoryRead(memory,object+0x6b0,stack)||stack||
           !InventoryString(memory,object+0x540,record)||record.find("/loreobjects/")==std::string::npos)return false;
    }
    output.swap(resolved);return true;
}
}
