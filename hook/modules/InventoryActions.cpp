#include "LiveActionAbi.h"
#include "LiveInventoryReaderCore.h"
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
#define GDIA_INVENTORY_MODULE_REVISION "module-v6"
#endif

namespace {
using namespace gdia::live;
GdiaActionHostV1 host={};bool ready=false;
struct Identity {std::uintptr_t object;std::string fingerprint,opaque;Identity():object(0){}Identity(std::uintptr_t o,std::string f,std::string i):object(o),fingerprint(std::move(f)),opaque(std::move(i)){} };
std::map<unsigned,Identity> identities;

bool CopySafely(std::uintptr_t address,void* out,std::size_t size){
    if(address<0x10000||address>UINTPTR_MAX-size)return false;
    __try{std::memcpy(out,reinterpret_cast<const void*>(address),size);return true;}
    __except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
class GameInventoryMemory final:public InventoryMemory{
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
    GameInventoryMemory memory;std::vector<InventoryItem> raw;if(!CaptureInventory(memory,player,raw))return 0;
    std::map<unsigned,Identity> next;std::string json="{\"revision\":\"" GDIA_INVENTORY_MODULE_REVISION "\",\"items\":[";bool first=true;
    for(const auto& item:raw){
        std::string fingerprint;if(!HashBytes(item.fingerprintMaterial,fingerprint))return 0;
        auto previous=identities.find(item.internalId);std::string opaque;
        if(previous!=identities.end()&&previous->second.object==item.internalObject&&previous->second.fingerprint==fingerprint)opaque=previous->second.opaque;
        else opaque=NewId();if(opaque.empty())return 0;next[item.internalId]={item.internalObject,fingerprint,opaque};
        if(!first)json+=',';first=false;
        json+="{\"itemId\":\""+opaque+"\",\"fingerprint\":\""+fingerprint+"\",\"record\":\""+Escape(item.record)+
            "\",\"prefix\":\""+Escape(item.prefix)+"\",\"suffix\":\""+Escape(item.suffix)+"\",\"component\":\""+Escape(item.component)+
            "\",\"augment\":\""+Escape(item.augment)+"\",\"bag\":"+std::to_string(item.bag)+",\"x\":"+std::to_string(item.x)+
            ",\"y\":"+std::to_string(item.y)+",\"stack\":"+std::to_string(item.stack)+"}";
        if(json.size()>59000)return 0;
    }
    json+="]}";if(!Write(json,response,capacity))return 0;identities.swap(next);return 1;
}
int GDIA_ACTION_CALL DebugViews(const char* bytes,std::uint32_t length,char* response,std::uint32_t capacity){
    if(!ready||!host.player||!bytes||length>4096)return 0;std::string input(bytes,length),text;if(!Field(input,"start",text))return 0;
    char* tail=nullptr;unsigned long parsed=std::strtoul(text.c_str(),&tail,10);if(!tail||*tail||parsed<0x400||parsed>0x6000||(parsed&7))return 0;
    unsigned start=static_cast<unsigned>(parsed),end=start>0x6000-0x3f8?0x6000:start+0x3f8;
    auto player=reinterpret_cast<std::uintptr_t>(host.player());if(!player)return 0;
    GameInventoryMemory memory;std::string json="{\"candidates\":[";bool first=true;unsigned reported=0;
    for(unsigned offset=start;offset<=end&&reported<32;offset+=8){
        std::uintptr_t sacks=0;unsigned count=0;if(!InventoryVector(memory,player+offset,8,8,sacks,count)||!count)continue;
        bool valid=true;std::uint64_t nodes=0;for(unsigned bag=0;bag<count;++bag){std::uintptr_t sack=0,head=0;std::uint64_t size=0;unsigned char nil=0;
            if(!InventoryRead(memory,sacks+bag*8,sack)||sack<0x10000||!InventoryRead(memory,sack+0x20,head)||
               !InventoryRead(memory,sack+0x28,size)||size>256||!InventoryRead(memory,head+0x19,nil)||nil!=1){valid=false;break;}nodes+=size;}
        if(!valid||!nodes)continue;
        if(!first)json+=',';first=false;json+="{\"offset\":"+std::to_string(offset)+",\"bags\":"+std::to_string(count)+",\"nodes\":"+std::to_string(nodes)+"}";++reported;
    }
    json+="]}";return Write(json,response,capacity)?1:0;
}
int GDIA_ACTION_CALL QuickDrop(const char* bytes,std::uint32_t length,char* response,std::uint32_t capacity){
    if(!ready||!bytes||length>4096)return 0;std::string json(bytes,length),item,fingerprint,target;
    if(!Field(json,"itemId",item)||!Field(json,"fingerprint",fingerprint)||!Field(json,"target",target)||target!="transfer")return 0;
    unsigned internalId=0;void* object=nullptr;for(const auto& pair:identities)if(pair.second.opaque==item&&pair.second.fingerprint==fingerprint){internalId=pair.first;object=reinterpret_cast<void*>(pair.second.object);break;}
    if(!internalId||!object)return 0;auto engine=host.gameEngine(),player=host.player();if(!engine||!player)return 0;
    using IsOpen=bool (__fastcall*)(void*);using Create=void* (__fastcall*)(void*,const void*);using Drop=bool (__fastcall*)(void*,std::uint32_t);using Delete=void (__fastcall*)(void*);
    auto open=reinterpret_cast<IsOpen>(host.resolveExport(L"Game.dll","?IsTransferOpen@GameEngine@GAME@@QEBA_NXZ"));
    auto create=reinterpret_cast<Create>(host.resolveExport(L"Game.dll","?CreatePrimaryCursorHandler@Item@GAME@@UEAAPEAVCursorHandler@2@PEBVCharacter@2@@Z"));
    auto drop=reinterpret_cast<Drop>(host.resolveExport(L"Game.dll","?QuickDropInTransfer@CursorHandlerItemMove@GAME@@UEAA_NI@Z"));
    auto destroy=reinterpret_cast<Delete>(host.resolveExport(L"Game.dll","?DeleteThis@CursorHandler@GAME@@UEAAXXZ"));
    if(!open||!create||!drop||!destroy||!open(engine))return 0;void* handler=create(object,player);if(!handler)return 0;
    bool moved=drop(handler,internalId);destroy(handler);if(!moved||!Write("{\"moved\":true}",response,capacity))return 0;return 1;
}
void GDIA_ACTION_CALL Shutdown(){identities.clear();ready=false;host={};}
const GdiaActionV1 actions[]={{"inventory.snapshot",Snapshot},{"inventory.debug_views",DebugViews},{"item.quick_drop",QuickDrop}};
const GdiaActionModuleV1 module={sizeof module,2,"inventory-actions-v2",3,actions,Shutdown};
}
extern "C" __declspec(dllexport) const GdiaActionModuleV1* GDIA_ACTION_CALL GDIA_GetActionModuleV1(const GdiaActionHostV1* value){
    if(!value||value->size!=sizeof *value||value->abiVersion!=2||!value->resolveExport||!value->gameEngine||!value->player||!value->resolveObjectId)return nullptr;
    host=*value;ready=true;return &module;
}
