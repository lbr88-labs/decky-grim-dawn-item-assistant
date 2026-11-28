#include "LiveActionAbi.h"
#include <windows.h>
#include <cstdio>
#include <cstring>

namespace {
GdiaActionHostV1 host{};
template<class T> T game(const char* symbol) {
    return reinterpret_cast<T>(host.resolveExport(L"Game.dll", symbol));
}
using Getter = const void* (*)(const void*);
using Rank = unsigned (*)(const void*);
using Flag = bool (*)(const void*);
struct SkillVector { const void** begin; const void** end; const void** capacity; };
struct GameString { union { char small[16]; const char* heap; }; size_t size, capacity; };
int GDIA_ACTION_CALL snapshot(const char* payload, unsigned length, char* out, unsigned capacity) {
    if (!payload || length != 2 || memcmp(payload,"{}",2) || !out || capacity < 64) return 0;
    auto list = game<Getter>("?GetSkillList@Character@GAME@@QEBAAEBV?$vector@PEAVSkill@GAME@@@mem@@XZ");
    auto points = game<Rank>("?GetSkillPoints@Character@GAME@@QEBA?BIXZ");
    auto rank = game<Rank>("?GetSkillLevel@Skill@GAME@@QEBA?BIXZ");
    auto tag = game<Getter>("?GetDisplayNameTag@Skill@GAME@@QEBAAEBV?$basic_string@DU?$char_traits@D@std@@V?$allocator@D@2@@std@@XZ");
    auto active = game<Getter>("?GetMainPlayer@GameEngine@GAME@@QEBAPEAVPlayer@2@XZ");
    auto loading = game<Flag>("?IsGameLoading@GameEngine@GAME@@QEBA_NXZ");
    if (!list || !points || !rank || !tag || !active || !loading) return 0;
    __try {
        auto engine = host.gameEngine();
        if (!engine || loading(engine)) return 0;
        auto player = active(engine);
        if (!player || player != host.player()) return 0;
        auto v = static_cast<const SkillVector*>(list(player));
        if (!v || !v->begin || v->end < v->begin || v->end > v->capacity || v->end-v->begin > 1024) return 0;
        int pos = snprintf(out, capacity, "{\"unspent\":%u,\"skills\":[",points(player));
        bool first = true;
        for (auto it=v->begin; it!=v->end; ++it) {
            if (!*it) return 0;
            unsigned level = rank(*it);
            if (!level) continue;
            auto name = static_cast<const GameString*>(tag(*it));
            if (!name || name->size > 200 || name->size > name->capacity) return 0;
            const char* label = name->capacity < 16 ? name->small : name->heap;
            if (!label) return 0;
            for (size_t i=0; i<name->size; ++i)
                if ((unsigned char)label[i]<32 || label[i]=='"' || label[i]=='\\') return 0;
            int n=snprintf(out+pos,capacity-pos,"%s{\"tag\":\"%.*s\",\"level\":%u}",first?"":",",(int)name->size,label,level);
            if (n<0 || (unsigned)n>=capacity-pos) return 0;
            pos+=n; first=false;
        }
        if (capacity-pos<3) return 0;
        memcpy(out+pos,"]}",3);
        return 1;
    } __except(EXCEPTION_EXECUTE_HANDLER) {out[0]=0;return 0;}
}
// One bounded purchase on the qualified build. The expected starting state
// makes a replay harmless even across a transport timeout.
int GDIA_ACTION_CALL advanceNecromancer(const char* payload,unsigned length,char* out,unsigned capacity) {
    static constexpr char request[]="{\"from\":29,\"to\":32}";
    if (!payload || length!=sizeof(request)-1 || memcmp(payload,request,length) || !out || capacity<64) return 0;
    auto list=game<Getter>("?GetSkillList@Character@GAME@@QEBAAEBV?$vector@PEAVSkill@GAME@@@mem@@XZ");
    auto points=game<Rank>("?GetSkillPoints@Character@GAME@@QEBA?BIXZ");
    auto rank=game<Rank>("?GetSkillLevel@Skill@GAME@@QEBA?BIXZ");
    auto tag=game<Getter>("?GetDisplayNameTag@Skill@GAME@@QEBAAEBV?$basic_string@DU?$char_traits@D@std@@V?$allocator@D@2@@std@@XZ");
    auto active=game<Getter>("?GetMainPlayer@GameEngine@GAME@@QEBAPEAVPlayer@2@XZ");
    auto loading=game<Flag>("?IsGameLoading@GameEngine@GAME@@QEBA_NXZ");
    auto manager=game<Getter>("?GetSkillManager@Character@GAME@@QEAAAEAVSkillManager@2@XZ");
    auto increment=game<void(*)(const void*,unsigned,unsigned)>("?IncrementSkill@SkillManager@GAME@@QEAAXII@Z");
    auto spend=game<void(*)(const void*)>("?SubtractSkillPoint@Character@GAME@@QEAAXXZ");
    auto id=reinterpret_cast<Rank>(host.resolveExport(L"Engine.dll","?GetObjectId@Object@GAME@@QEBAIXZ"));
    if (!list||!points||!rank||!tag||!active||!loading||!manager||!increment||!spend||!id||!host.resolveObjectId) return 0;
    bool started=false;
    __try {
        auto engine=host.gameEngine();
        if (!engine || loading(engine)) return 0;
        auto player=active(engine);
        if (!player || player!=host.player() || points(player)!=3) return 0;
        auto skills=static_cast<const SkillVector*>(list(player));
        if (!skills || !skills->begin || skills->end<skills->begin || skills->end>skills->capacity || skills->end-skills->begin>1024) return 0;
        const void* target=nullptr;
        constexpr char name[]="tagGDX1Class08SkillName00A";
        for (auto it=skills->begin;it!=skills->end;++it) {
            if (!*it) return 0;
            auto s=static_cast<const GameString*>(tag(*it));
            if (s && s->size==sizeof(name)-1 && s->capacity>=s->size && !memcmp(s->heap,name,s->size)) {
                if (target) return 0;
                target=*it;
            }
        }
        if (!target || rank(target)!=29) return 0;
        auto skillId=id(target);
        auto mgr=manager(player);
        if (!mgr || !skillId || host.resolveObjectId(skillId)!=target) return 0;
        started=true;
        for (unsigned i=0;i<3;++i) {
            increment(mgr,skillId,1);
            if (rank(target)!=30+i) return 2;
            if (points(player)==3-i) spend(player);
            if (points(player)!=2-i) return 2;
        }
        strcpy(out,"{\"mastery\":32,\"unspent\":0}");
        return 1;
    } __except(EXCEPTION_EXECUTE_HANDLER) { return started?2:0; }
}
const GdiaActionV1 actions[]={{"skills.snapshot",snapshot},{"skills.advance_necromancer",advanceNecromancer}};
const GdiaActionModuleV1 module={sizeof module,2,"skill-reader-v2",2,actions,nullptr};
}
extern "C" __declspec(dllexport) const GdiaActionModuleV1* GDIA_ACTION_CALL GDIA_GetActionModuleV1(const GdiaActionHostV1* value) {
    if (!value || value->size!=sizeof host || value->abiVersion!=2 || !value->resolveExport || !value->player || !value->gameEngine) return nullptr;
    host=*value; return &module;
}
