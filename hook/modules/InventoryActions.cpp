#include "LiveActionAbi.h"
#include <Windows.h>
#include <cstdint>
#include <cstring>
#include <string>

namespace {
const GdiaActionHostV1* host=nullptr;
bool Field(const std::string& json,const std::string& key,std::string& value){
    auto at=json.find("\""+key+"\"");if(at==std::string::npos)return false;at=json.find(':',at);if(at==std::string::npos)return false;
    at=json.find('"',at);if(at==std::string::npos)return false;auto end=json.find('"',at+1);if(end==std::string::npos||json.find('\\',at+1)<end)return false;
    value=json.substr(at+1,end-at-1);return true;
}
int GDIA_ACTION_CALL QuickDrop(const char* bytes,std::uint32_t length,char* response,std::uint32_t capacity){
    if(!host||!bytes||!response||capacity<15||length>4096)return 0;std::string json(bytes,length),item,fingerprint,target;
    if(!Field(json,"itemId",item)||!Field(json,"fingerprint",fingerprint)||!Field(json,"target",target)||target!="transfer")return 0;
    std::uint32_t internalId=0;void* object=nullptr;if(!host->resolveItem(item.c_str(),fingerprint.c_str(),&internalId,&object))return 0;
    auto engine=host->gameEngine(),player=host->player();if(!engine||!player)return 0;
    using IsOpen=bool (__fastcall*)(void*);using Create=void* (__fastcall*)(void*,const void*);using Drop=bool (__fastcall*)(void*,std::uint32_t);using Delete=void (__fastcall*)(void*);
    auto open=reinterpret_cast<IsOpen>(host->resolveExport(L"Game.dll","?IsTransferOpen@GameEngine@GAME@@QEBA_NXZ"));
    auto create=reinterpret_cast<Create>(host->resolveExport(L"Game.dll","?CreatePrimaryCursorHandler@Item@GAME@@UEAAPEAVCursorHandler@2@PEBVCharacter@2@@Z"));
    auto drop=reinterpret_cast<Drop>(host->resolveExport(L"Game.dll","?QuickDropInTransfer@CursorHandlerItemMove@GAME@@UEAA_NI@Z"));
    auto destroy=reinterpret_cast<Delete>(host->resolveExport(L"Game.dll","?DeleteThis@CursorHandler@GAME@@UEAAXXZ"));
    if(!open||!create||!drop||!destroy||!open(engine))return 0;void* handler=create(object,player);if(!handler)return 0;
    bool moved=drop(handler,internalId);destroy(handler);const char result[]="{\"moved\":true}";if(!moved||sizeof result>capacity)return 0;
    std::memcpy(response,result,sizeof result);return 1;
}
const GdiaActionV1 actions[]={{"item.quick_drop",QuickDrop}};
const GdiaActionModuleV1 module={sizeof module,1,"inventory-actions-v1",1,actions,nullptr};
}
extern "C" __declspec(dllexport) const GdiaActionModuleV1* GDIA_ACTION_CALL GDIA_GetActionModuleV1(const GdiaActionHostV1* value){
    if(!value||value->size!=sizeof *value||value->abiVersion!=1)return nullptr;host=value;return &module;
}
