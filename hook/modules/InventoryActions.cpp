#include "LiveActionAbi.h"
#include "LiveCarriedItems.h"
#include "LiveReagentDepositCore.h"
#include <Windows.h>
#include <objbase.h>
#include <wincrypt.h>
#include <cstdint>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <utility>
#include <vector>

#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "ole32.lib")
#ifndef GDIA_INVENTORY_MODULE_REVISION
#define GDIA_INVENTORY_MODULE_REVISION "module-v19"
#endif

namespace {
using namespace gdia::live;
GdiaActionHostV1 host={};bool ready=false;
struct Identity {std::uintptr_t object;unsigned stack;std::string fingerprint,opaque;Identity():object(0),stack(0){}Identity(std::uintptr_t o,unsigned s,std::string f,std::string i):object(o),stack(s),fingerprint(std::move(f)),opaque(std::move(i)){} };
std::map<unsigned,Identity> identities;

bool CopySafely(std::uintptr_t address,void* out,std::size_t size){
    if(address<0x10000||address>UINTPTR_MAX-size)return false;
    SIZE_T copied=0;
    return ReadProcessMemory(GetCurrentProcess(),reinterpret_cast<const void*>(address),out,size,&copied) && copied==size;
}
class GameInventoryMemory final:public InventoryMemory,public ReagentDepositMemory{
public:
    bool Read(std::uintptr_t address,void* out,std::size_t size) override{return CopySafely(address,out,size);}
    std::uintptr_t Resolve(unsigned id) override{return ready&&host.resolveObjectId?reinterpret_cast<std::uintptr_t>(host.resolveObjectId(id)):0;}
};
bool HashBytes(const std::string& value,std::string& hex){
    HCRYPTPROV provider=0;HCRYPTHASH hash=0;unsigned char digest[32];DWORD size=32;
    bool ok=CryptAcquireContextW(&provider,nullptr,nullptr,PROV_RSA_AES,CRYPT_VERIFYCONTEXT)!=FALSE;
    if(ok)ok=CryptCreateHash(provider,CALG_SHA_256,0,0,&hash)!=FALSE;
    if(ok)ok=CryptHashData(hash,reinterpret_cast<const BYTE*>(value.data()),static_cast<DWORD>(value.size()),0)!=FALSE;
    if(ok)ok=CryptGetHashParam(hash,HP_HASHVAL,digest,&size,0)&&size==32;
    if(ok){const char digits[]="0123456789abcdef";hex.clear();for(auto b:digest){hex+=digits[b>>4];hex+=digits[b&15];}}
    if(hash)CryptDestroyHash(hash);if(provider)CryptReleaseContext(provider,0);return ok;
}
std::string NewId(){
    GUID id;if(CoCreateGuid(&id)!=S_OK)return {};
    char text[37];sprintf_s(text,"%08lx-%04x-%04x-%02x%02x-%02x%02x%02x%02x%02x%02x",id.Data1,id.Data2,id.Data3,
        id.Data4[0],id.Data4[1],id.Data4[2],id.Data4[3],id.Data4[4],id.Data4[5],id.Data4[6],id.Data4[7]);return text;
}
std::string Escape(const std::string& value){
    std::string out;out.reserve(value.size()+8);const char digits[]="0123456789abcdef";
    for(unsigned char c:value){switch(c){case '"':out+="\\\"";break;case '\\':out+="\\\\";break;case '\b':out+="\\b";break;
        case '\f':out+="\\f";break;case '\n':out+="\\n";break;case '\r':out+="\\r";break;case '\t':out+="\\t";break;
        default:if(c<32){out+="\\u00";out+=digits[c>>4];out+=digits[c&15];}else out+=static_cast<char>(c);}}
    return out;
}
bool Write(const std::string& value,char* response,std::uint32_t capacity){
    if(!response||value.size()+1>capacity)return false;std::memcpy(response,value.c_str(),value.size()+1);return true;
}
bool Field(const std::string& json,const std::string& key,std::string& value){
    auto at=json.find("\""+key+"\"");if(at==std::string::npos)return false;at=json.find(':',at);if(at==std::string::npos)return false;
    at=json.find('"',at);if(at==std::string::npos)return false;auto end=json.find('"',at+1);if(end==std::string::npos||json.find('\\',at+1)<end)return false;
    value=json.substr(at+1,end-at-1);return true;
}
int GDIA_ACTION_CALL Snapshot(const char*,std::uint32_t length,char* response,std::uint32_t capacity){
    if(!ready||!host.player||length>4096)return 0;auto player=reinterpret_cast<std::uintptr_t>(host.player());if(!player)return 0;
    GameInventoryMemory memory;std::vector<InventoryItem> raw;if(!CarriedItems(host,memory,raw))return 0;
    std::map<unsigned,Identity> next;std::string json="{\"revision\":\"" GDIA_INVENTORY_MODULE_REVISION "\",\"items\":[";bool first=true;
    for(const auto& item:raw){
        std::string fingerprint;if(!HashBytes(item.fingerprintMaterial,fingerprint))return 0;
        auto previous=identities.find(item.internalId);std::string opaque;
        if(previous!=identities.end()&&previous->second.object==item.internalObject&&previous->second.fingerprint==fingerprint)opaque=previous->second.opaque;
        else opaque=NewId();if(opaque.empty())return 0;next[item.internalId]={item.internalObject,item.stack,fingerprint,opaque};
        if(!first)json+=',';first=false;
        json+="{\"itemId\":\""+opaque+"\",\"fingerprint\":\""+fingerprint+"\",\"record\":\""+Escape(item.record)+
            "\",\"prefix\":\""+Escape(item.prefix)+"\",\"suffix\":\""+Escape(item.suffix)+"\",\"component\":\""+Escape(item.component)+
            "\",\"augment\":\""+Escape(item.augment)+"\",\"bag\":"+std::to_string(item.bag)+",\"x\":"+std::to_string(item.x)+
            ",\"y\":"+std::to_string(item.y)+",\"stack\":"+std::to_string(item.stack)+"}";
        if(json.size()>59000)return 0;
    }
    json+="]}";if(!Write(json,response,capacity))return 0;identities.swap(next);return 1;
}
int GDIA_ACTION_CALL DebugViews(const char*,std::uint32_t length,char* response,std::uint32_t capacity){
    if(!ready||!host.player||length>4096)return 0;
    auto player=reinterpret_cast<std::uintptr_t>(host.player());if(!player)return 0;
    GameInventoryMemory memory;std::uintptr_t ids=0,auxIds=0,sacks=0,primarySack=0,primaryHead=0;unsigned owned=0,auxOwned=0,extra=0;
    std::uint64_t primaryNodes=0;unsigned char primaryNil=0;
    const bool idsOk=InventoryVector(memory,player+0xd88,4,256,ids,owned);
    const bool auxIdsOk=InventoryVector(memory,player+0x5d0,12,256,auxIds,auxOwned);
    const bool bagsOk=InventoryVector(memory,player+0x4820,8,8,sacks,extra);
    const bool primaryOk=InventoryRead(memory,player+0xda0,primarySack)&&primarySack>=0x10000&&
        InventoryRead(memory,primarySack+0x20,primaryHead)&&
        InventoryRead(memory,primarySack+0x28,primaryNodes)&&primaryNodes<=256&&
        InventoryRead(memory,primaryHead+0x19,primaryNil)&&primaryNil==1;
    const std::string json="{\"idsOk\":"+std::string(idsOk?"true":"false")+
        ",\"ownedIds\":"+std::to_string(owned)+",\"auxIdsOk\":"+(auxIdsOk?"true":"false")+
        ",\"auxOwnedIds\":"+std::to_string(auxOwned)+",\"primaryOk\":"+(primaryOk?"true":"false")+
        ",\"primaryNodes\":"+std::to_string(primaryNodes)+",\"primaryHeadNil\":"+std::to_string(primaryNil)+
        ",\"bagsOk\":"+(bagsOk?"true":"false")+",\"extraBags\":"+std::to_string(extra)+"}";
    return Write(json,response,capacity)?1:0;
}
using NativeDeposit=void (__fastcall*)(void*);
bool InvokeDepositSafely(void* controller,NativeDeposit deposit){
    __try{deposit(controller);return true;}
    __except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
int GDIA_ACTION_CALL DepositReagents(const char* bytes,std::uint32_t length,char* response,std::uint32_t capacity){
    static const char success[]="{\"invoked\":true}";
    if(!ready||!bytes||length!=2||std::memcmp(bytes,"{}",2)||!response||capacity<sizeof success)return 0;
    using PlayerGetter=void* (__fastcall*)(void*);using BoolGetter=bool (__fastcall*)(void*);
    auto engine=host.gameEngine?host.gameEngine():nullptr;
    auto cachedPlayer=host.player?host.player():nullptr;
    auto getPlayer=host.resolveExport?reinterpret_cast<PlayerGetter>(host.resolveExport(
        L"Game.dll","?GetMainPlayer@GameEngine@GAME@@QEBAPEAVPlayer@2@XZ")):nullptr;
    auto isLoading=host.resolveExport?reinterpret_cast<BoolGetter>(host.resolveExport(
        L"Game.dll","?IsGameLoading@GameEngine@GAME@@QEBA_NXZ")):nullptr;
    auto isOnline=host.resolveExport?reinterpret_cast<BoolGetter>(host.resolveExport(
        L"Game.dll","?IsGameEngineOnline@GameEngine@GAME@@QEBA_NXZ")):nullptr;
    auto deposit=host.resolveExport?reinterpret_cast<NativeDeposit>(host.resolveExport(
        L"Game.dll","?DepositReagents@PlayerInventoryCtrl@GAME@@QEAAXXZ")):nullptr;
    if(!engine||!cachedPlayer||!getPlayer||!isLoading||!isOnline||!deposit||isLoading(engine)||!isOnline(engine))return 0;
    auto freshPlayer=getPlayer(engine);if(!freshPlayer||freshPlayer!=cachedPlayer)return 0;
    GameInventoryMemory memory;std::uintptr_t controller=0;
    if(!ResolveReagentDepositController(memory,reinterpret_cast<std::uintptr_t>(freshPlayer),controller))return 0;
    if(!InvokeDepositSafely(reinterpret_cast<void*>(controller),deposit))return 2;
    return Write(success,response,capacity)?1:0;
}
int GDIA_ACTION_CALL OpenTransfer(const char*,std::uint32_t length,char* response,std::uint32_t capacity){
    if(!ready||length>4096)return 0;auto engine=host.gameEngine();if(!engine)return 0;
    using SetOpen=void (__fastcall*)(void*,bool);using IsOpen=bool (__fastcall*)(void*);
    auto setOpen=reinterpret_cast<SetOpen>(host.resolveExport(L"Game.dll","?SetTransferOpen@GameEngine@GAME@@QEAAX_N@Z"));
    auto isOpen=reinterpret_cast<IsOpen>(host.resolveExport(L"Game.dll","?IsTransferOpen@GameEngine@GAME@@QEBA_NXZ"));
    if(!setOpen||!isOpen)return 0;setOpen(engine,true);
    return isOpen(engine)&&Write("{\"opened\":true}",response,capacity)?1:0;
}
int GDIA_ACTION_CALL QuickDrop(const char* bytes,std::uint32_t length,char* response,std::uint32_t capacity){
    if(!ready||!bytes||length>4096)return 0;std::string json(bytes,length),item,fingerprint,target;
    if(!Field(json,"itemId",item)||!Field(json,"fingerprint",fingerprint)||!Field(json,"target",target)||(target!="transfer"&&target!="ia_deposit"&&target!="build_bag"))return 0;
    unsigned internalId=0;void* object=nullptr;const Identity* selected=nullptr;for(const auto& pair:identities)if(pair.second.opaque==item&&pair.second.fingerprint==fingerprint){internalId=pair.first;object=reinterpret_cast<void*>(pair.second.object);selected=&pair.second;break;}
    if(!internalId||!object||!selected||!selected->stack)return 0;auto engine=host.gameEngine(),player=host.player();if(!engine||!player)return 0;
    using IsOpen=bool (__fastcall*)(void*);using Create=void* (__fastcall*)(void*,const void*);using Drop=bool (__fastcall*)(void*,std::uint32_t);using Delete=void (__fastcall*)(void*);
    auto open=reinterpret_cast<IsOpen>(host.resolveExport(L"Game.dll","?IsTransferOpen@GameEngine@GAME@@QEBA_NXZ"));
    auto destroy=reinterpret_cast<Delete>(host.resolveExport(L"Game.dll","?DeleteThis@CursorHandler@GAME@@UEAAXXZ"));
    auto create=reinterpret_cast<Create>(host.resolveExport(L"Game.dll","?CreatePrimaryCursorHandler@Item@GAME@@UEAAPEAVCursorHandler@2@PEBVCharacter@2@@Z"));
    auto drop=reinterpret_cast<Drop>(host.resolveExport(L"Game.dll","?QuickDropInTransfer@CursorHandlerItemMove@GAME@@UEAA_NI@Z"));
    auto setPlayer=reinterpret_cast<void(*)(void*,void*)>(host.resolveExport(L"Game.dll","?SetPlayer@CursorHandler@GAME@@QEAAXPEAVPlayer@2@@Z"));
    auto getPlayer=reinterpret_cast<void*(*)(void*)>(host.resolveExport(L"Game.dll","?GetPlayer@CursorHandler@GAME@@IEAAPEAVPlayer@2@XZ"));
    auto getController=reinterpret_cast<void*(*)(void*)>(host.resolveExport(L"Game.dll","?GetPlayerCtrl@CursorHandler@GAME@@IEAAPEAVControllerPlayer@2@XZ"));
    auto mainPlayer=reinterpret_cast<void*(*)(void*)>(host.resolveExport(L"Game.dll","?GetMainPlayer@GameEngine@GAME@@QEBAPEAVPlayer@2@XZ"));
    auto controllerId=reinterpret_cast<unsigned(*)(void*)>(host.resolveExport(L"Game.dll","?GetControllerId@Character@GAME@@QEBA?BIXZ"));
    auto setId=reinterpret_cast<void(*)(void*,unsigned)>(host.resolveExport(L"Game.dll","?SetId@CursorHandlerItemMove@GAME@@UEAAXI@Z"));
    auto getId=reinterpret_cast<unsigned(*)(void*)>(host.resolveExport(L"Game.dll","?GetId@CursorHandlerItemMove@GAME@@UEAAIXZ"));
    auto selectedTab=reinterpret_cast<unsigned(*)(void*)>(host.resolveExport(L"Game.dll","?GetSelectedTransferSackNumber@GameEngine@GAME@@QEBAIXZ"));
    auto tabs=reinterpret_cast<std::uintptr_t(*)(void*)>(host.resolveExport(L"Game.dll","?GetPlayerTransfer@GameEngine@GAME@@QEAAAEAV?$vector@PEAVInventorySack@GAME@@@mem@@XZ"));
    const auto expectedTable=host.resolveExport(L"Game.dll","??_7CursorHandlerItemMove@GAME@@6B@");
    if(!open||!destroy||!create||!drop||!setId||!getId||!selectedTab||!tabs||!expectedTable||!open(engine))return 0;
    GameInventoryMemory memory;
    std::uintptr_t firstTab=0;
    unsigned tabCount=0;
    const unsigned tab=selectedTab(engine);
    if(!InventoryVector(memory,tabs(engine),sizeof(void*),32,firstTab,tabCount)||tab>=tabCount)return 0;
    std::vector<InventoryItem> current;
    if(!CarriedItems(host,memory,current))return 0;
    bool found=false;
    for(const auto& entry:current){
        if(entry.internalId!=internalId||entry.internalObject!=reinterpret_cast<std::uintptr_t>(object))continue;
        std::string currentHash;
        found=entry.stack==selected->stack && HashBytes(entry.fingerprintMaterial,currentHash) && currentHash==fingerprint;
        break;
    }
    if(!found)return 0;
    if(!setPlayer||!getPlayer||!getController||!mainPlayer||!controllerId||mainPlayer(engine)!=player)return 0;
    auto controller=host.resolveObjectId(controllerId(player));
    if(!controller)return 0;
    unsigned destination=tab;
    using GetSack=void*(*)(void*,int);
    using Contains=bool(*)(void*,unsigned);
    void* buildBag=nullptr;
    void* sourceBag=nullptr;
    Contains contains=nullptr;
    if(target!="transfer"){
        if(tab+1!=tabCount)return 0;
        auto inventory=reinterpret_cast<void*(*)(void*)>(host.resolveExport(L"Game.dll","?GetInventoryCtrl@ControllerPlayer@GAME@@QEAAAEAVPlayerInventoryCtrl@2@XZ"));
        auto count=reinterpret_cast<unsigned(*)(void*)>(host.resolveExport(L"Game.dll","?GetNumberOfSacks@PlayerInventoryCtrl@GAME@@QEBAIXZ"));
        auto getSack=reinterpret_cast<GetSack>(host.resolveExport(L"Game.dll","?GetSack@PlayerInventoryCtrl@GAME@@QEAAPEAVInventorySack@2@H@Z"));
        contains=reinterpret_cast<Contains>(host.resolveExport(L"Game.dll","?ContainsItem@InventorySack@GAME@@QEBA_NI@Z"));
        if(!inventory||!count||!getSack||!contains)return 0;
        auto bags=inventory(controller);if(!bags)return 0;
        auto size=count(bags);if(size==0||size>16)return 0;
        bool inBag=false;
        for(unsigned index=0;index<size;++index){
            auto sack=getSack(bags,index);if(!sack)return 0;
            if(contains(sack,internalId)){
                if(inBag)return 0;
                sourceBag=sack;inBag=true;
            }
            if(index==1)buildBag=sack;
        }
        if(!inBag)return 0;
        if(target=="build_bag"){
            if(!buildBag)return 0;
            if(contains(buildBag,internalId))return Write("{\"alreadyInBag\":true}",response,capacity)?1:0;
            destination=1;
            drop=reinterpret_cast<Drop>(host.resolveExport(L"Game.dll","?QuickDropInInventory@CursorHandlerItemMove@GAME@@UEAA_NI@Z"));
            if(!drop)return 0;
        }
    }
    void* handler=create(object,player);
    void* table=nullptr;
    if(!handler||!CopySafely(reinterpret_cast<std::uintptr_t>(handler),&table,sizeof table)||table!=expectedTable)return 0;
    setPlayer(handler,player);
    if(getPlayer(handler)!=player||getController(handler)!=controller){
        destroy(handler);
        return 0;
    }
    setId(handler,internalId);
    const bool moved=getId(handler)==internalId && drop(handler,destination);
    destroy(handler);
    if(moved&&target=="build_bag"&&(!contains(buildBag,internalId)||contains(sourceBag,internalId)))return 2;
    return moved&&Write("{\"moved\":true}",response,capacity)?1:0;
}
void GDIA_ACTION_CALL Shutdown(){identities.clear();ready=false;host={};}
const GdiaActionV1 actions[]={{"inventory.snapshot",Snapshot},{"inventory.debug_views",DebugViews},{"inventory.deposit_reagents",DepositReagents},{"transfer.open",OpenTransfer},{"item.quick_drop",QuickDrop}};
const GdiaActionModuleV1 module={sizeof module,2,"inventory-actions-v2",5,actions,Shutdown};
}
extern "C" __declspec(dllexport) const GdiaActionModuleV1* GDIA_ACTION_CALL GDIA_GetActionModuleV1(const GdiaActionHostV1* value){
    if(!value||value->size!=sizeof *value||value->abiVersion!=2||!value->resolveExport||!value->gameEngine||!value->player||!value->resolveObjectId)return nullptr;
    host=*value;ready=true;return &module;
}
