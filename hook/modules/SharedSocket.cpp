#include "LiveActionAbi.h"
#include <windows.h>
#include <cstdio>
#include "LiveInventoryReaderCore.h"
#include <cstring>
namespace{
GdiaActionHostV1 h{};
template<class T>T fn(const char*n){return reinterpret_cast<T>(h.resolveExport(L"Game.dll",n));}
using namespace gdia::live;
struct Memory:InventoryMemory{
 bool Read(uintptr_t a,void* o,size_t n)override{SIZE_T got=0;return ReadProcessMemory(GetCurrentProcess(),(void*)a,o,n,&got)&&got==n;}
 uintptr_t Resolve(unsigned id)override{return (uintptr_t)h.resolveObjectId(id);}
};
struct GameString{union {char local[16];const char* ptr;};size_t len,cap;};
bool matches(char* obj,unsigned off,const char* value){
 GameString s{};SIZE_T got=0;char buf[256]={};size_t len=strlen(value);
 if(len>=sizeof buf||!ReadProcessMemory(GetCurrentProcess(),obj+0x538+off,&s,sizeof s,&got)||got!=sizeof s||s.len!=len||s.cap<len)return false;
 if(s.cap<16)return !memcmp(s.local,value,len);
 return ReadProcessMemory(GetCurrentProcess(),s.ptr,buf,len,&got)&&got==len&&!memcmp(buf,value,len);
}
int run(bool onlyCount,const char*p,unsigned n,char*out,unsigned cap){
 if(!p||!out||n>=640||cap<50)return 0;
 char body[640]={},component[256]={},target[256]={};unsigned slot=0;memcpy(body,p,n);
 if(sscanf(body,"{\"choice\":\"%u|%249[a-zA-Z0-9/_.]|%249[a-zA-Z0-9/_.]\"}",&slot,component,target)!=3||slot<1||slot>14||strncmp(component,"records/items/materia/",sizeof("records/items/materia/")-1)){snprintf(out,cap,"{\"guard\":%d}",__LINE__);return 1;}
 if (!onlyCount) {
     auto engine = h.gameEngine();
     auto stashOpen = fn<bool(*)(void*)>("?IsTransferOpen@GameEngine@GAME@@QEBA_NXZ");
     if (!engine || !stashOpen || !stashOpen(engine)) return 0;
 }
 using Ptr=void*(*)(void*);using U=unsigned(*)(void*);
 auto playerNow=fn<Ptr>("?GetMainPlayer@GameEngine@GAME@@QEBAPEAVPlayer@2@XZ");
 auto ownerId=fn<U>("?GetControllerId@Character@GAME@@QEBA?BIXZ");
 auto equip=fn<Ptr>("?GetEquipmentCtrl@ControllerCharacter@GAME@@QEAAAEAVEquipmentCtrl@2@XZ");
 auto slotId=fn<unsigned(*)(void*,unsigned)>("?GetItemId@EquipmentCtrl@GAME@@QEBAIW4EquipmentCtrlLocation@2@@Z");
 auto level=fn<U>("?GetLevelRequirement@Item@GAME@@UEBAIXZ");
 auto gearLevel=fn<U>("?GetLevelRequirement@ItemEquipment@GAME@@UEBAIXZ");
 auto allowed=fn<bool(*)(void*,void*,bool,bool,bool*)>("?CanRelicBeUsedOn@ItemRelic@GAME@@UEBA_NPEAVEntity@2@_N1AEA_N@Z");
 auto make=fn<void*(*)(void*,void*)>("?CreateSecondaryCursorHandler@ItemRelic@GAME@@UEAAPEAVCursorHandler@2@PEBVCharacter@2@@Z");
 auto set=fn<void(*)(void*,unsigned)>("?SetId@CursorHandlerRelicCombine@GAME@@UEAAXI@Z");
 auto apply=fn<bool(*)(void*,unsigned)>("?PrimaryEquipActivate@CursorHandlerRelicCombine@GAME@@UEAA_NW4EquipmentCtrlLocation@2@@Z");
 auto destroy=fn<void(*)(void*)>("?DeleteThis@CursorHandler@GAME@@UEAAXXZ");
 if(!playerNow||!ownerId||!equip||!slotId||!level||!gearLevel||!allowed||!make||!set||!apply||!destroy){snprintf(out,cap,"{\"guard\":%d}",__LINE__);return 1;}
 {
 auto player=(char*)h.player();if(!player||player!=playerNow(h.gameEngine())){snprintf(out,cap,"{\"guard\":%d}",__LINE__);return 1;}
 auto owner=h.resolveObjectId(ownerId(player));if(!owner){snprintf(out,cap,"{\"guard\":%d}",__LINE__);return 1;}
 auto eq=equip(owner);if(!eq){snprintf(out,cap,"{\"guard\":%d}",__LINE__);return 1;}auto gid=slotId(eq,slot);
 const bool neck=slot==2&&!strcmp(component,"records/items/materia/compa_wardstone.dbr")&&!strcmp(target,"records/items/gearaccessories/necklaces/a03_necklace02.dbr");
 const bool ring=slot==7&&!strcmp(component,"records/items/materia/compa_corpsedust.dbr")&&!strcmp(target,"records/items/gearaccessories/rings/a002_ring02.dbr");
 if(!neck&&!ring)return 0;
 auto gear=(char*)h.resolveObjectId(gid);
 if(!gid||!gear||!matches(gear,8,target))return 0;
 auto bank=fn<uintptr_t(*)(void*)>("?GetPlayerReagents@GameEngine@GAME@@QEBAAEBV?$map@V?$basic_string@DU?$char_traits@D@std@@V?$allocator@D@2@@std@@UReagentData@GAME@@@mem@@XZ");
 if(!bank)return 0;
 Memory m;auto map=bank(h.gameEngine());uintptr_t head,node;unsigned id=0;
 if(!InventoryRead(m,map,head)||!InventoryRead(m,head+8,node))return 0;
 for(unsigned depth=0;node!=head && depth<64;++depth){
     std::string key;if(!InventoryString(m,node+32,key))return 0;
     if(key==component){if(!InventoryRead(m,node+64,id))return 0;break;}
     if(!InventoryRead(m,node+(key<component?16:0),node))return 0;
 }
 if(!id)return 0;
 auto item=(char*)h.resolveObjectId(id);if(!item||!matches(item,8,component))return 0;
 unsigned stack=0;SIZE_T got=0;if(!ReadProcessMemory(GetCurrentProcess(),item+0x6b0,&stack,4,&got)||got!=4)return 0;
 if(onlyCount){snprintf(out,cap,"{\"count\":%u}",stack);return 1;}
 if(!stack||!matches(gear,0x90,""))return 0;
 auto charLevel=fn<U>("?GetCharLevel@Character@GAME@@QEBA?BIXZ");if(!charLevel||charLevel(player)<7||level(item)>charLevel(player)||gearLevel(gear)>charLevel(player)){snprintf(out,cap,"{\"guard\":%d}",__LINE__);return 1;}
 auto handler=make(item,player);if(!handler)return 0;
 bool confirm=false;
 bool compatible=allowed(item,gear,*((bool*)handler+0x48),false,&confirm);
 if(!compatible){destroy(handler);snprintf(out,cap,"{\"compatible\":%d,\"confirm\":%d}",compatible,confirm);return 1;}
 auto use=fn<bool(*)(void*,unsigned,unsigned,unsigned,unsigned,bool)>("?UseItemOn@ControllerPlayer@GAME@@UEAA_NIIW4ItemSource@2@I_N@Z");
 auto has=fn<bool(*)(void*)>("?HasRelic@ItemEquipment@GAME@@QEBA_NXZ");
 auto source=*reinterpret_cast<unsigned*>((char*)handler+0x34);
 destroy(handler);if(!use||!has||has(gear)||source!=1)return 0;
 bool ok=use(owner,id,gid,7,0,false);
 if(!ok){snprintf(out,cap,"{\"guard\":%d}",__LINE__);return 1;}strcpy(out,"{\"submitted\":true}");return 1;
 }{snprintf(out,cap,"{\"guard\":%d}",__LINE__);return 1;}
}
int GDIA_ACTION_CALL applyBank(const char*p,unsigned n,char*o,unsigned c){return run(false,p,n,o,c);}
int GDIA_ACTION_CALL countBank(const char*p,unsigned n,char*o,unsigned c){return run(true,p,n,o,c);}
const GdiaActionV1 actions[]={{"component.socket_stored",applyBank},{"component.socket_stock",countBank}};
const GdiaActionModuleV1 mod={sizeof mod,2,"stored-socket-v2",2,actions,nullptr};
}
extern "C" __declspec(dllexport) const GdiaActionModuleV1* GDIA_ACTION_CALL GDIA_GetActionModuleV1(const GdiaActionHostV1*x){if(!x||x->abiVersion!=2||x->size!=sizeof h)return nullptr;h=*x;return &mod;}
