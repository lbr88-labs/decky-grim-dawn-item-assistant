#include "LiveActionAbi.h"
#include <cstring>
namespace {
GdiaActionHostV1 host{};
template<typename T> T resolve(const char* symbol) {
    return reinterpret_cast<T>(host.resolveExport(L"Game.dll",symbol));
}
int GDIA_ACTION_CALL sortMain(const char*,unsigned length,char* out,unsigned capacity) {
    if(length!=2||capacity<16)return 0;
    auto player=host.player();
    auto controllerId=resolve<unsigned(*)(void*)>("?GetControllerId@Character@GAME@@QEBA?BIXZ");
    auto inventory=resolve<void*(*)(void*)>("?GetInventoryCtrl@ControllerPlayer@GAME@@QEAAAEAVPlayerInventoryCtrl@2@XZ");
    auto sort=resolve<void(*)(void*,unsigned)>("?SortPrimarySack@PlayerInventoryCtrl@GAME@@QEAAXI@Z");
    if(!player||!controllerId||!inventory||!sort)return 0;
    auto controller=host.resolveObjectId(controllerId(player));
    if(!controller)return 0;
    auto bags=inventory(controller);
    if(!bags)return 0;
    sort(bags,0);
    std::strcpy(out,"{\"sorted\":true}");return 1;
}
const GdiaActionV1 actions[]={{"inventory.sort_main",sortMain}};
const GdiaActionModuleV1 module={sizeof module,2,"sort-main-bag",1,actions,nullptr};
}
extern "C" __declspec(dllexport) const GdiaActionModuleV1* GDIA_ACTION_CALL GDIA_GetActionModuleV1(const GdiaActionHostV1* h){
    if(!h||h->abiVersion!=2||h->size!=sizeof host)return nullptr;
    host=*h;return &module;
}
