#include "LiveActionAbi.h"
#include <windows.h>
#include <cstdio>

namespace {
GdiaActionHostV1 host{};
using Address = uintptr_t;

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
    for (auto p=begin; p<end; p+=8) {
        Address page;
        unsigned char open;
        if (!Read(p,page) || !page || !Read(page+16,open) || open>1) return false;
        if (open) {
            if (!id || (active && active!=id)) return false;
            active=id;
        }
    }
    return Visit(left,sentinel,budget,active) && Visit(right,sentinel,budget,active);
}

int GDIA_ACTION_CALL State(const char*, unsigned length, char* out, unsigned capacity) {
    if (length!=2 || capacity<96) return 0;
    Address engine=reinterpret_cast<Address>(host.gameEngine()), manager, tree, root;
    auto player=host.player();
    auto iron=reinterpret_cast<unsigned(*)(void*)>(host.resolveExport(L"Game.dll","?GetCurrentMoney@Character@GAME@@QEBA?BIXZ"));
    if (!engine || !player || !iron || !Read(engine+0x40f8,manager) || !manager ||
        !Read(manager+16,tree) || !tree || !Read(tree+8,root)) return 0;
    unsigned budget=256,active=0;
    if (!Visit(root,tree,budget,active)) return 0;
    std::snprintf(out,capacity,"{\"open\":%s,\"market\":%u,\"iron\":%u}",active?"true":"false",active,iron(player));
    return 1;
}
const GdiaActionV1 actions[]={{"merchant.state",State}};
const GdiaActionModuleV1 module={sizeof module,2,"merchant-state-v1",1,actions,nullptr};
}
extern "C" __declspec(dllexport) const GdiaActionModuleV1* GDIA_ACTION_CALL GDIA_GetActionModuleV1(const GdiaActionHostV1* h) {
    if (!h || h->abiVersion!=2 || h->size!=sizeof host) return nullptr;
    host=*h;
    return &module;
}
