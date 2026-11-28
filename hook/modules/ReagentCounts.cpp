#include "LiveActionAbi.h"
#include "LiveInventoryReaderCore.h"
#include <windows.h>
namespace {
using namespace gdia::live;
GdiaActionHostV1 h{};
template<class T>T fn(const char* n){return reinterpret_cast<T>(h.resolveExport(L"Game.dll",n));}
struct Memory:InventoryMemory{
 bool Read(uintptr_t a,void* o,size_t n)override{SIZE_T got=0;return ReadProcessMemory(GetCurrentProcess(),(void*)a,o,n,&got)&&got==n;}
 uintptr_t Resolve(unsigned id)override{return (uintptr_t)h.resolveObjectId(id);}
};
int GDIA_ACTION_CALL scan(const char*,unsigned n,char*out,unsigned cap){
 if(n!=2||!out)return 0;
 using Get=uintptr_t(*)(void*);
 auto engine=h.gameEngine(),player=h.player();
 if(!engine||!player)return 0;
 auto transfer=fn<Get>("?GetPlayerTransfer@GameEngine@GAME@@QEAAAEAV?$vector@PEAVInventorySack@GAME@@@mem@@XZ");
 auto stash=fn<Get>("?GetPrivateStash@Player@GAME@@QEAAAEAV?$vector@PEAVInventorySack@GAME@@@mem@@XZ");
 auto bank=fn<Get>("?GetPlayerReagents@GameEngine@GAME@@QEBAAEBV?$map@V?$basic_string@DU?$char_traits@D@std@@V?$allocator@D@2@@std@@UReagentData@GAME@@@mem@@XZ");
 auto items=fn<Get>("?GetInventory@InventorySack@GAME@@QEBAAEBV?$map@IVRect@GAME@@@mem@@XZ");
 if(!transfer||!stash||!bank||!items)return 0;
 Memory m;std::string json="[";
 for(int src=0;src<3;src++){
 std::vector<uintptr_t> maps;
 if(src==2)maps.push_back(bank(engine));
 else {auto v=src==0?transfer(engine):stash(player);uintptr_t begin;unsigned count;
 if(!InventoryVector(m,v,8,32,begin,count))return 0;
 for(unsigned i=0;i<count;++i){uintptr_t sack;if(!InventoryRead(m,begin+i*8,sack)||!sack)return 0;maps.push_back(items((void*)sack));}}
 for(auto map:maps){uintptr_t head,root;size_t count;
 if(!InventoryRead(m,map,head)||!InventoryRead(m,map+8,count)||count>4096||!InventoryRead(m,head+8,root))return 0;
 std::vector<uintptr_t> pending{root};std::set<uintptr_t> seen;
 while(!pending.empty()){auto a=pending.back();pending.pop_back();if(a==head)continue;
 uintptr_t l,r;if(!seen.insert(a).second||seen.size()>count||!InventoryRead(m,a,l)||!InventoryRead(m,a+16,r))return 0;pending.push_back(l);pending.push_back(r);
 std::string record;
 if(src==2){if(!InventoryString(m,a+32,record))return 0;}
 else {unsigned id;if(!InventoryRead(m,a+28,id)||!id)return 0;auto obj=m.Resolve(id);if(!obj||!InventoryString(m,obj+0x540,record))return 0;}
 if(record.find("records/items/materia/")!=0||record.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789/_.")!=std::string::npos)continue;
 if(src!=2)continue;
 unsigned id=0,stack=0;if(!InventoryRead(m,a+64,id))return 0;
 auto obj=m.Resolve(id);std::string actual;
 if(!obj||!InventoryString(m,obj+0x540,actual)||actual!=record||!InventoryRead(m,obj+0x6b0,stack))return 0;
 if(json.size()>1)json+=",";json+="[\""+record+"\","+std::to_string(stack)+"]";
 }}
 }json+="]";if(json.size()+1>cap)return 0;memcpy(out,json.c_str(),json.size()+1);return 1;
}
const GdiaActionV1 a[]={{"stores.reagent_counts",scan}};
const GdiaActionModuleV1 mod={sizeof mod,2,"reagent-counts-v1",1,a,nullptr};
}
extern "C" __declspec(dllexport) const GdiaActionModuleV1* GDIA_ACTION_CALL GDIA_GetActionModuleV1(const GdiaActionHostV1*x){if(!x||x->abiVersion!=2||x->size!=sizeof h)return nullptr;h=*x;return &mod;}
