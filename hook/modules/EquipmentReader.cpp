#include "LiveActionAbi.h"
#include <windows.h>
#include <cstdio>
#include <cstring>
namespace {
GdiaActionHostV1 host{};
template<class T> T get(const char* n) {return reinterpret_cast<T>(host.resolveExport(L"Game.dll",n));}
struct GameString {union {char small[16];const char* heap;};size_t size,capacity;};
int GDIA_ACTION_CALL snapshot(const char* p,unsigned n,char* out,unsigned cap){
    if(!p || n!=2 || memcmp(p,"{}",2) || !out || cap<64) return 0;
    using Ptr=void*(*)(void*);
    auto active=get<Ptr>("?GetMainPlayer@GameEngine@GAME@@QEBAPEAVPlayer@2@XZ");
    auto controllerId=get<unsigned(*)(void*)>("?GetControllerId@Character@GAME@@QEBA?BIXZ");
    auto equipment=get<Ptr>("?GetEquipmentCtrl@ControllerCharacter@GAME@@QEAAAEAVEquipmentCtrl@2@XZ");
    auto itemId=get<unsigned(*)(void*,unsigned)>("?GetItemId@EquipmentCtrl@GAME@@QEBAIW4EquipmentCtrlLocation@2@@Z");
    if(!active||!controllerId||!equipment||!itemId)return 0;
    __try {
        auto player=host.player();
        if(!player || player!=active(host.gameEngine()))return 0;
        auto owner=host.resolveObjectId(controllerId(player));
        if(!owner)return 0;
        auto ctrl=equipment(owner);
        if(!ctrl)return 0;
        unsigned pos=0;
        out[pos++]='[';
        for(unsigned slot=1;slot<=14;++slot){
            unsigned id=itemId(ctrl,slot);
            if(!id)continue;
            auto obj=static_cast<char*>(host.resolveObjectId(id));
            if(!obj || *reinterpret_cast<unsigned*>(obj+0x538)!=id)return 0;
            if(pos>1)out[pos++]=',';
            out[pos++]='[';
            for(unsigned offset:{8u,0x28u,0x48u,0x90u,0xd8u}){
                auto s=reinterpret_cast<GameString*>(obj+0x538+offset);
                if(s->size>256 || s->size>s->capacity || pos+s->size+10>=cap)return 0;
                auto label=s->capacity<16?s->small:s->heap;
                if(offset!=8)out[pos++]=',';
                out[pos++]='"';
                for(size_t i=0;i<s->size;++i){char c=label[i];if(c<32||c=='"'||c=='\\')return 0;out[pos++]=c;}
                out[pos++]='"';
            }
            out[pos++]=']';
        }
        out[pos++]=']';out[pos]=0;return 1;
    } __except(EXCEPTION_EXECUTE_HANDLER){return 0;}
}
const GdiaActionV1 actions[]={{"equipment.records",snapshot}};
const GdiaActionModuleV1 module={sizeof module,2,"equipped-gear-v1",1,actions,nullptr};
}
extern "C" __declspec(dllexport) const GdiaActionModuleV1* GDIA_ACTION_CALL GDIA_GetActionModuleV1(const GdiaActionHostV1* h){
    if(!h||h->size!=sizeof host||h->abiVersion!=2||!h->resolveObjectId||!h->gameEngine||!h->player||!h->resolveExport)return nullptr;
    host=*h;return &module;
}
