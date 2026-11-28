#include "LiveActionAbi.h"
#include <windows.h>
#include <cstdio>
namespace{GdiaActionHostV1 h{};
template<class T>T fn(const char*n){return (T)h.resolveExport(L"Game.dll",n);}
int GDIA_ACTION_CALL run(const char*,unsigned n,char*out,unsigned cap){if(n!=2||cap<80)return 0;auto e=h.gameEngine();if(!e)return 0;
auto open=fn<bool(*)(void*)>("?IsTransferOpen@GameEngine@GAME@@QEBA_NXZ");auto sel=fn<unsigned(*)(void*)>("?GetSelectedTransferSackNumber@GameEngine@GAME@@QEBAIXZ");
auto vec=fn<void*(*)(void*)>("?GetPlayerTransfer@GameEngine@GAME@@QEAAAEAV?$vector@PEAVInventorySack@GAME@@@mem@@XZ");if(!open||!sel||!vec)return 0;
uintptr_t v[2];SIZE_T got=0;if(!ReadProcessMemory(GetCurrentProcess(),vec(e),v,sizeof v,&got)||got!=sizeof v||v[1]<v[0]||(v[1]-v[0])>256)return 0;
snprintf(out,cap,"{\"open\":%d,\"tab\":%u,\"total\":%u}",open(e),sel(e),unsigned((v[1]-v[0])/8));return 1;}
const GdiaActionV1 a[]={{"transfer.current_tab",run}};const GdiaActionModuleV1 mod={sizeof mod,2,"transfer-tab-reader",1,a,nullptr};}
extern "C" __declspec(dllexport) const GdiaActionModuleV1* GDIA_ACTION_CALL GDIA_GetActionModuleV1(const GdiaActionHostV1*x){if(!x||x->abiVersion!=2||x->size!=sizeof h)return nullptr;h=*x;return &mod;}
