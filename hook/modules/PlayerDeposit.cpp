#include "LiveActionAbi.h"
#include <cstring>
namespace {
GdiaActionHostV1 h{};
template<class T>T fn(const char*n){return reinterpret_cast<T>(h.resolveExport(L"Game.dll",n));}
int GDIA_ACTION_CALL run(const char*p,unsigned n,char*out,unsigned cap){
 if(n!=2||!p||memcmp(p,"{}",2)||!out||cap<30)return 0;
 using Ptr=void*(*)(void*);
 auto current=fn<Ptr>("?GetMainPlayer@GameEngine@GAME@@QEBAPEAVPlayer@2@XZ");
 auto cid=fn<unsigned(*)(void*)>("?GetControllerId@Character@GAME@@QEBA?BIXZ");
 auto inventory=fn<Ptr>("?GetInventoryCtrl@ControllerPlayer@GAME@@QEAAAEAVPlayerInventoryCtrl@2@XZ");
 auto deposit=fn<void(*)(void*)>("?DepositReagents@PlayerInventoryCtrl@GAME@@QEAAXXZ");
 auto loading=fn<bool(*)(void*)>("?IsGameLoading@GameEngine@GAME@@QEBA_NXZ");
 auto engine=h.gameEngine();auto player=h.player();if(!current||!cid||!inventory||!deposit||!loading||!engine||!player||loading(engine)||player!=current(engine))return 0;
 auto id=cid(player);if(!id)return 0;auto owner=h.resolveObjectId(id);if(!owner)return 0;auto ctrl=inventory(owner);if(!ctrl)return 0;
 deposit(ctrl);strcpy(out,"{\"invoked\":true}");return 1;
}
const GdiaActionV1 actions[]={{"player.deposit_reagents",run}};
const GdiaActionModuleV1 mod={sizeof mod,2,"player-deposit",1,actions,nullptr};
}
extern "C" __declspec(dllexport) const GdiaActionModuleV1* GDIA_ACTION_CALL GDIA_GetActionModuleV1(const GdiaActionHostV1*x){if(!x||x->abiVersion!=2||x->size!=sizeof h)return nullptr;h=*x;return &mod;}
