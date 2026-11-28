#include "LiveActionAbi.h"
#include <cstdio>
namespace {
GdiaActionHostV1 host{};
using Read = unsigned(*)(void*);
int GDIA_ACTION_CALL progress(const char*,unsigned length,char* out,unsigned capacity) {
    auto player=host.player();
    auto level=reinterpret_cast<Read>(host.resolveExport(L"Game.dll","?GetCharLevel@Character@GAME@@QEBA?BIXZ"));
    auto attributes=reinterpret_cast<Read>(host.resolveExport(L"Game.dll","?GetModifierPoints@Character@GAME@@QEBA?BIXZ"));
    auto skills=reinterpret_cast<Read>(host.resolveExport(L"Game.dll","?GetSkillPoints@Character@GAME@@QEBA?BIXZ"));
    if(length!=2||!player||!level||!attributes||!skills||capacity<100)return 0;
    std::snprintf(out,capacity,"{\"level\":%u,\"attributePoints\":%u,\"skillPoints\":%u}",level(player),attributes(player),skills(player));
    return 1;
}
const GdiaActionV1 actions[]={{"character.progress",progress}};
const GdiaActionModuleV1 module={sizeof module,2,"character-progress",1,actions,nullptr};
}
extern "C" __declspec(dllexport) const GdiaActionModuleV1* GDIA_ACTION_CALL GDIA_GetActionModuleV1(const GdiaActionHostV1* h) {
    if(!h||h->abiVersion!=2||h->size!=sizeof host)return nullptr;
    host=*h;return &module;
}
