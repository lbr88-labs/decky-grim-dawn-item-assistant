#include "LiveContextReader.h"
#include "LiveContextReaderCore.h"
#include "LiveContextSchemas.h"
#include "LiveContextFeatures.h"
#include "LiveInventoryReaderCore.h"
#ifdef GDIA_LIVE_INVENTORY_PUMP
#include "LiveReadPump.h"
#include "LiveActionHost.h"
#endif
#include <Windows.h>
#include <wincrypt.h>
#include <objbase.h>
#include <atomic>
#include <cstdio>
#include <memory>
#include <map>

#pragma comment(lib, "advapi32.lib")

namespace {
using namespace gdia::live;
typedef bool (__fastcall* BoolGetter)(void*);
typedef void* (__fastcall* PlayerGetter)(void*);
typedef void* (__fastcall* InventoryItemsGetter)(void*);
typedef void* (__fastcall* SackGetter)(void*,int);
typedef void* (__fastcall* SackInventoryGetter)(void*);
typedef unsigned (__cdecl* MaximumSacksGetter)();

std::atomic<bool> ready(false);
std::atomic<DWORD> gameThread(0);
HMODULE module = nullptr;
BoolGetter loading = nullptr, online = nullptr;
PlayerGetter player = nullptr;
void** engineSlot = nullptr;
ContextTracker tracker;
std::unique_ptr<Core> core;
std::int64_t observedAt = 0;
std::uint64_t lastGeneration = 1;
typedef void* (__fastcall* ManagerGetter)();
typedef void* (__fastcall* ObjectLookup)(void*,unsigned);
ManagerGetter getManager=nullptr;
ObjectLookup lookupObject=nullptr;
InventoryItemsGetter inventoryItems=nullptr;
SackGetter getSack=nullptr;
SackInventoryGetter sackInventory=nullptr;
MaximumSacksGetter maximumSacks=nullptr;
std::uintptr_t currentPlayer=0;
std::string characterId;
std::map<unsigned,std::pair<std::uintptr_t,std::pair<std::string,std::string>>> identities;
#ifdef GDIA_LIVE_INVENTORY_PUMP
ActionHost actionHost;
#endif

void* InventoryItemsSafely(void* value){__try{return inventoryItems(value);}__except(EXCEPTION_EXECUTE_HANDLER){return nullptr;}}
void* SackSafely(void* value,int index){__try{return getSack(value,index);}__except(EXCEPTION_EXECUTE_HANDLER){return nullptr;}}
void* SackInventorySafely(void* value){__try{return sackInventory(value);}__except(EXCEPTION_EXECUTE_HANDLER){return nullptr;}}
unsigned MaximumSacksSafely(){__try{return maximumSacks();}__except(EXCEPTION_EXECUTE_HANDLER){return 0;}}

std::string NewId() {
    GUID id;if(CoCreateGuid(&id)!=S_OK)return {};
    char text[37];sprintf_s(text,"%08lx-%04x-%04x-%02x%02x-%02x%02x%02x%02x%02x%02x",id.Data1,id.Data2,id.Data3,
        id.Data4[0],id.Data4[1],id.Data4[2],id.Data4[3],id.Data4[4],id.Data4[5],id.Data4[6],id.Data4[7]);return text;
}
bool HashBytes(const std::string& value,std::string& hex) {
    HCRYPTPROV provider=0;HCRYPTHASH hash=0;unsigned char digest[32];DWORD size=32;
    bool ok=CryptAcquireContextW(&provider,nullptr,nullptr,PROV_RSA_AES,CRYPT_VERIFYCONTEXT)!=FALSE;
    if(ok)ok=CryptCreateHash(provider,CALG_SHA_256,0,0,&hash)!=FALSE;
    if(ok)ok=CryptHashData(hash,reinterpret_cast<const BYTE*>(value.data()),static_cast<DWORD>(value.size()),0)!=FALSE;
    if(ok)ok=CryptGetHashParam(hash,HP_HASHVAL,digest,&size,0)&&size==32;
    if(ok){const char digits[]="0123456789abcdef";hex.clear();for(auto b:digest){hex+=digits[b>>4];hex+=digits[b&15];}}
    if(hash)CryptDestroyHash(hash);if(provider)CryptReleaseContext(provider,0);return ok;
}
#ifdef GDIA_LIVE_INVENTORY_PUMP
bool ResolveOpaque(const char* opaque,const char* fingerprint,std::uint32_t* internalId,void** object){
    if(!opaque||!fingerprint||!internalId||!object)return false;
    for(const auto& pair:identities)if(pair.second.second.second==opaque&&pair.second.second.first==fingerprint){
        *internalId=pair.first;*object=reinterpret_cast<void*>(pair.second.first);return true;}return false;
}
void* CurrentEngine(){return engineSlot?*engineSlot:nullptr;}void* CurrentPlayer(){return reinterpret_cast<void*>(currentPlayer);}
#endif

bool CopySafely(std::uintptr_t address,void* out,std::size_t size) {
    if(address<0x10000||address>UINTPTR_MAX-size)return false;
    __try {std::memcpy(out,reinterpret_cast<const void*>(address),size);return true;}
    __except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
std::uintptr_t ResolveSafely(unsigned id) {
    __try {return reinterpret_cast<std::uintptr_t>(lookupObject(getManager(),id));}
    __except(EXCEPTION_EXECUTE_HANDLER){return 0;}
}
class GameInventoryMemory : public InventoryMemory {
public:
    bool Read(std::uintptr_t address,void* out,std::size_t size) override {return CopySafely(address,out,size);}
    std::uintptr_t Resolve(unsigned id) override {
        auto object=ResolveSafely(id);std::uintptr_t table=0,typeGetter=0;unsigned char code[8]={};
        if(!object||!InventoryRead(*this,object,table)||!InventoryRead(*this,table,typeGetter)||
           !Read(typeGetter,code,8)||code[0]!=0x48||code[1]!=0x8d||code[2]!=0x05||code[7]!=0xc3)return 0;
        const auto base=reinterpret_cast<std::uintptr_t>(module);
        if(typeGetter<base||typeGetter>=base+0x5ee000)return 0;
        std::int32_t displacement;std::memcpy(&displacement,code+3,4);
        auto type=static_cast<std::uintptr_t>(typeGetter+7+displacement);
        for(unsigned i=0;i<16&&type;++i){
            if(type==base+0xa5b8a0)return object;
            if(type<base+0x600000||type>=base+0xae5000||!InventoryRead(*this,type+0x10,type))return 0;
        }
        return 0;
    }
} inventoryMemory;
class ObservedInventory : public InventoryReader {
public:
    bool Read(std::vector<InventoryDescriptor>& out) override {
        Context context;if(!tracker.Read(NowForReader(),context)||!context.worldLoaded||!currentPlayer)return false;
        void* ids=InventoryItemsSafely(reinterpret_cast<void*>(currentPlayer));unsigned maximum=MaximumSacksSafely();
        std::vector<std::uintptr_t> maps;if(maximum<1||maximum>8)return false;
        for(unsigned index=0;index<maximum;++index){void* sack=SackSafely(reinterpret_cast<void*>(currentPlayer),static_cast<int>(index));
            if(sack){void* map=SackInventorySafely(sack);if(!map)return false;maps.push_back(reinterpret_cast<std::uintptr_t>(map));}}
        std::vector<InventoryItem> raw;if(!ids||!CaptureInventoryViews(inventoryMemory,reinterpret_cast<std::uintptr_t>(ids),maps,raw))return false;
        std::vector<InventoryDescriptor> result;decltype(identities) next;
        for(const auto& item:raw){
            std::string fingerprint;if(!HashBytes(item.fingerprintMaterial,fingerprint))return false;
            auto previous=identities.find(item.internalId);std::string id;
            if(previous!=identities.end()&&previous->second.first==item.internalObject&&previous->second.second.first==fingerprint)
                id=previous->second.second.second;
            else id=NewId();
            if(id.empty())return false;
            next[item.internalId]={item.internalObject,{fingerprint,id}};
            InventoryDescriptor value;value.itemId=id;value.fingerprint=fingerprint;value.record=item.record;
            value.prefix=item.prefix;value.suffix=item.suffix;value.component=item.component;value.augment=item.augment;
            value.bag=item.bag;value.x=item.x;value.y=item.y;value.stack=item.stack;result.push_back(value);
        }
        identities.swap(next);out.swap(result);return true;
    }
private:static std::int64_t NowForReader();
} inventoryReader;

std::int64_t Now() {
    FILETIME time; GetSystemTimeAsFileTime(&time);
    ULARGE_INTEGER value; value.LowPart = time.dwLowDateTime; value.HighPart = time.dwHighDateTime;
    return static_cast<std::int64_t>(value.QuadPart / 10000 - 11644473600000ULL);
}
std::int64_t ObservedInventory::NowForReader(){return Now();}

bool HashModuleFile(HMODULE target, std::uint64_t expectedSize, std::string& hex) {
    wchar_t path[32768];
    const DWORD length = GetModuleFileNameW(target, path, 32768);
    if (!length || length >= 32768) return false;
    HANDLE file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                              FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER size;
    if (!GetFileSizeEx(file, &size) || size.QuadPart < 0 || static_cast<std::uint64_t>(size.QuadPart) != expectedSize) { CloseHandle(file); return false; }
    HCRYPTPROV provider = 0; HCRYPTHASH hash = 0;
    bool ok = CryptAcquireContextW(&provider, nullptr, nullptr, PROV_RSA_AES, CRYPT_VERIFYCONTEXT) != FALSE;
    if (ok) ok = CryptCreateHash(provider, CALG_SHA_256, 0, 0, &hash) != FALSE;
    unsigned char buffer[65536]; DWORD count = 0;
    std::uint64_t total = 0;
    while (ok) {
        if (!ReadFile(file, buffer, sizeof buffer, &count, nullptr)) { ok = false; break; }
        if (!count) break;
        total += count;
        if (total > expectedSize || !CryptHashData(hash, buffer, count, 0)) { ok = false; break; }
    }
    unsigned char digest[32]; DWORD bytes = sizeof digest;
    if (ok) ok = total == expectedSize && CryptGetHashParam(hash, HP_HASHVAL, digest, &bytes, 0) && bytes == 32;
    if (ok) {
        static const char digits[] = "0123456789abcdef";
        hex.clear(); hex.reserve(64);
        for (unsigned char byte : digest) { hex += digits[byte >> 4]; hex += digits[byte & 15]; }
    }
    if (hash) CryptDestroyHash(hash);
    if (provider) CryptReleaseContext(provider, 0);
    CloseHandle(file);
    return ok;
}

bool CodeMatches(const char* name, ContextExport symbol, std::size_t length, FARPROC& result) {
    result = GetProcAddress(module, name);
    if (!result) return false;
    const std::uintptr_t base = reinterpret_cast<std::uintptr_t>(module);
    const std::uintptr_t address = reinterpret_cast<std::uintptr_t>(result);
    if (address < base || address - base > 0xae5000 - length) return false;
    MEMORY_BASIC_INFORMATION memory = {};
    if (VirtualQuery(reinterpret_cast<const void*>(address), &memory, sizeof memory) != sizeof memory ||
        memory.AllocationBase != module || memory.State != MEM_COMMIT ||
        (memory.Protect & (PAGE_GUARD | PAGE_NOACCESS)) ||
        !(memory.Protect & (PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY))) return false;
    return MatchContextSignature(symbol, static_cast<std::uint32_t>(address - base),
                                 reinterpret_cast<const unsigned char*>(result), length);
}

// Primitive-only SEH boundary: game object teardown must fail observation closed.
bool ObserveSafely(void* engine, bool& isLoading, bool& isOnline, std::uintptr_t& key) {
    __try {
        if (engine != *engineSlot) return false;
        if (!engine) { isLoading = false; isOnline = false; key = 0; return true; }
        isLoading = loading(engine);
        isOnline = online(engine);
        key = !isLoading && isOnline ? reinterpret_cast<std::uintptr_t>(player(engine)) : 0;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

class ObservedReader : public ContextReader {
public:
    bool Read(Context& out) override { return tracker.Read(Now(), out); }
} reader;
}

void LiveContextInitialize() {
    // Explicit opt-in for the candidate runtime test. No automatic enablement.
    wchar_t enabled[2] = {};
    if (GetEnvironmentVariableW(L"GDIA_LIVE_CONTEXT_PROBE", enabled, 2) != 1 || enabled[0] != L'1') return;
    module = GetModuleHandleW(L"Game.dll");
    if (!module) return;
    auto dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(module);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE || dos->e_lfanew < 0 || dos->e_lfanew > 4096) return;
    auto nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(reinterpret_cast<const char*>(module) + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE || nt->FileHeader.Machine != IMAGE_FILE_MACHINE_AMD64 ||
        nt->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR64_MAGIC) return;
    std::string hash;
    if (!HashModuleFile(module, 11383296, hash) || !MatchContextBuild(hash, nt->FileHeader.TimeDateStamp,
                                                         nt->OptionalHeader.SizeOfImage)) return;
    HMODULE engine = GetModuleHandleW(L"Engine.dll");
    if (!engine || !HashModuleFile(engine, 4486656, hash)) return;
    auto engineDos = reinterpret_cast<const IMAGE_DOS_HEADER*>(engine);
    if (engineDos->e_magic != IMAGE_DOS_SIGNATURE || engineDos->e_lfanew < 0 || engineDos->e_lfanew > 4096) return;
    auto engineNt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(reinterpret_cast<const char*>(engine) + engineDos->e_lfanew);
    if (engineNt->Signature != IMAGE_NT_SIGNATURE || engineNt->FileHeader.Machine != IMAGE_FILE_MACHINE_AMD64 ||
        engineNt->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR64_MAGIC ||
        !MatchContextEngine(hash, engineNt->FileHeader.TimeDateStamp, engineNt->OptionalHeader.SizeOfImage)) return;
    FARPROC resolvedLoading, resolvedOnline, resolvedPlayer;
    if (!CodeMatches("?IsGameLoading@GameEngine@GAME@@QEBA_NXZ", ContextExport::Loading, 8, resolvedLoading) ||
        !CodeMatches("?IsGameEngineOnline@GameEngine@GAME@@QEBA_NXZ", ContextExport::Online, 5, resolvedOnline) ||
        !CodeMatches("?GetMainPlayer@GameEngine@GAME@@QEBAPEAVPlayer@2@XZ", ContextExport::MainPlayer, 28, resolvedPlayer)) return;
    const auto slot = GetProcAddress(module, "?gGameEngine@GAME@@3PEAVGameEngine@1@EA");
    if (reinterpret_cast<std::uintptr_t>(slot) - reinterpret_cast<std::uintptr_t>(module) != 0xa65288) return;
    engineSlot = reinterpret_cast<void**>(slot);
    const auto update = GetProcAddress(module, "?Update@GameEngine@GAME@@QEAAXH@Z");
    if (reinterpret_cast<std::uintptr_t>(update) - reinterpret_cast<std::uintptr_t>(module) != 0x2d4d60) return;
    loading = reinterpret_cast<BoolGetter>(resolvedLoading);
    online = reinterpret_cast<BoolGetter>(resolvedOnline);
    player = reinterpret_cast<PlayerGetter>(resolvedPlayer);
    const unsigned char inventoryGetter[]={0x48,0x8d,0x81,0x88,0x0d,0,0,0xc3};
    const unsigned char replicaGetter[]={0x48,0x8b,0xc2,0x48,0x8d,0x91,0x38,0x05,0,0,0x48,0x8b,0xc8,0xe9,0x5e,0x49,0xd1,0xff};
    unsigned char actual[sizeof replicaGetter]={};const auto base=reinterpret_cast<std::uintptr_t>(module);
    if(!CopySafely(base+0x63b80,actual,sizeof inventoryGetter)||std::memcmp(actual,inventoryGetter,sizeof inventoryGetter)||
       !CopySafely(base+0x323ef0,actual,sizeof replicaGetter)||std::memcmp(actual,replicaGetter,sizeof replicaGetter))return;
    getManager=reinterpret_cast<ManagerGetter>(GetProcAddress(engine,"?Get@?$Singleton@VObjectManager@GAME@@@GAME@@SAPEAVObjectManager@2@XZ"));
    const unsigned char lookupPrologue[]={0x48,0x89,0x5c,0x24,0x08,0x48,0x89,0x74,0x24,0x18,0x89,0x54,0x24,0x10,0x57};
    if(!getManager||!CopySafely(base+0x19d40,actual,sizeof lookupPrologue)||std::memcmp(actual,lookupPrologue,sizeof lookupPrologue))return;
    lookupObject=reinterpret_cast<ObjectLookup>(base+0x19d40);
    inventoryItems=reinterpret_cast<InventoryItemsGetter>(GetProcAddress(module,"?GetInventoryItems@Character@GAME@@QEBAAEBV?$vector@I@mem@@XZ"));
    getSack=reinterpret_cast<SackGetter>(GetProcAddress(module,"?GetSack@Player@GAME@@QEAAPEAVInventorySack@2@H@Z"));
    sackInventory=reinterpret_cast<SackInventoryGetter>(GetProcAddress(module,"?GetInventory@InventorySack@GAME@@QEBAAEBV?$map@IVRect@GAME@@@mem@@XZ"));
    maximumSacks=reinterpret_cast<MaximumSacksGetter>(GetProcAddress(module,"?GetMaximumSacks@Player@GAME@@SAIXZ"));
    if(!inventoryItems||!getSack||!sackInventory||!maximumSacks)return;
    GUID id;
    if (CoCreateGuid(&id) != S_OK) return;
    char session[37];
    sprintf_s(session, "%08lx-%04x-%04x-%02x%02x-%02x%02x%02x%02x%02x%02x", id.Data1, id.Data2, id.Data3,
        id.Data4[0], id.Data4[1], id.Data4[2], id.Data4[3], id.Data4[4], id.Data4[5], id.Data4[6], id.Data4[7]);
    #ifdef GDIA_LIVE_INVENTORY_PUMP
    actionHost.Initialize(ResolveOpaque,CurrentEngine,CurrentPlayer);
    #endif
    core.reset(new Core(session, true, &reader, LiveContextSchemaHashes(),
#ifdef GDIA_LIVE_INVENTORY_PUMP
        &inventoryReader,&actionHost
#else
        nullptr,nullptr
#endif
    ));
    ready.store(true, std::memory_order_release);
#ifdef GDIA_LIVE_INVENTORY_PUMP
    LiveReadPumpInitialize(session,LiveContextSchemaHashes());
#endif
}

void LiveContextTick(void* engine) {
    if (!ready.load(std::memory_order_acquire)) return;
    const DWORD thread = GetCurrentThreadId();
    DWORD unset = 0;
    gameThread.compare_exchange_strong(unset, thread);
    if (thread != gameThread.load()) return;
    const auto now = Now();
    if (now < observedAt || now - observedAt >= 250) {
    observedAt = now;
    bool isLoading = false, isOnline = false; std::uintptr_t key = 0;
    if (!ObserveSafely(engine, isLoading, isOnline, key)) tracker.Invalidate();
    else tracker.Observe(engine != nullptr, isLoading, isOnline, key, now);
    currentPlayer=key;
    if (tracker.Generation() != lastGeneration) {
        lastGeneration = tracker.Generation(); core->InvalidateWorld();
        identities.clear();
        characterId=key?NewId():"";
    }
    if(key&&characterId.empty())characterId=NewId();
    core->Tick(now);
    }
#ifdef GDIA_LIVE_INVENTORY_PUMP
    LiveReadPumpTick(characterId);
#endif
}

gdia::live::Result LiveContextDispatch(const gdia::live::Request& request) {
    if (!ready.load(std::memory_order_acquire) || !gameThread.load() || GetCurrentThreadId() != gameThread.load()) {
        gdia::live::Result result; result.error = gdia::live::Error::NotReady; return result;
    }
    return core->Dispatch(request, Now());
}
