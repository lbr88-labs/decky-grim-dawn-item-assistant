#include "LiveActionAbi.h"
#include <windows.h>
#include <string>
#include <vector>
#include <cstring>

namespace {
GdiaActionHostV1 host{};
using Address=uintptr_t;
template<class T> T resolve(const char* name){return reinterpret_cast<T>(host.resolveExport(L"Game.dll",name));}
template<class T> bool read(Address address,T& value){
    SIZE_T bytes=0;
    return ReadProcessMemory(GetCurrentProcess(),reinterpret_cast<void*>(address),&value,sizeof value,&bytes)&&bytes==sizeof value;
}
bool appendName(Address storage,std::string& json){
    size_t size,capacity;
    if(!storage||!read(storage+16,size)||!read(storage+24,capacity)||size>512||capacity<size)return false;
    Address text=storage;
    if(capacity>=8&&!read(storage,text))return false;
    std::wstring wide(size,L'\0');SIZE_T copied=0;
    if(size&&(!ReadProcessMemory(GetCurrentProcess(),(void*)text,wide.data(),size*2,&copied)||copied!=size*2))return false;
    char utf8[2048];int n=WideCharToMultiByte(CP_UTF8,0,wide.data(),int(size),utf8,sizeof utf8,nullptr,nullptr);
    json+='"';
    for(int i=0;i<n;i++){char c=utf8[i];if(c=='"'||c=='\\')json+='\\';if((unsigned char)c>=32)json+=c;}
    json+='"';return true;
}
int GDIA_ACTION_CALL snapshot(const char*,unsigned length,char*out,unsigned cap){
    if(length!=2||!host.player())return 0;
    auto exists=resolve<bool(*)()>("?HasInstantiated@?$Singleton@VQuest2Repository@GAME@@@GAME@@SA_NXZ");
    auto repo=resolve<Address(*)()>("?Get@?$Singleton@VQuest2Repository@GAME@@@GAME@@SAPEAVQuest2Repository@2@XZ");
    auto title=resolve<Address(*)(Address)>("?GetName@Quest2Task@GAME@@QEBAAEBV?$basic_string@GU?$char_traits@G@std@@V?$allocator@G@2@@std@@XZ");
    auto questTitle=resolve<Address(*)(Address)>("?GetName@Quest2@GAME@@QEBAAEBV?$basic_string@GU?$char_traits@G@std@@V?$allocator@G@2@@std@@XZ");
    if(!exists||!repo||!title||!questTitle||!exists())return 0;
    Address db=repo(),head,node;size_t count;
    if(!db||!read(db+8,head)||!read(db+16,count)||count>8192||!read(head,node))return 0;
    std::string json="[";
    for(size_t i=0;i<count;i++){
        Address quest,first,last;
        if(node==head||!read(node+24,quest)||!quest||!read(quest+48,first)||!read(quest+56,last)||last<first||(last-first)%8||last-first>8192)return 0;
        for(Address slot=first;slot<last;slot+=8){
            Address task,owner,resource;unsigned state;unsigned char hidden;
            if(!read(slot,task)||!task||!read(task+0x90,state)||!read(task+0xc1,hidden))return 0;
            if(state!=2||hidden)continue;
            if(!read(task,owner)||owner!=quest||!read(owner+40,resource)||!resource)return 0;
            if(json.size()>1)json+=",";
            json+="{\"quest\":";
            if(!appendName(questTitle(quest),json))return 0;
            json+=",\"task\":";
            if(!appendName(title(task),json))return 0;
            json+="}";
        }
        if(!read(node,node))return 0;
    }
    if(node!=head)return 0;
    json+="]";if(json.size()+1>cap)return 0;
    std::memcpy(out,json.c_str(),json.size()+1);return 1;
}
const GdiaActionV1 actions[]={{"quests.active",snapshot}};
const GdiaActionModuleV1 module={sizeof module,2,"quest-journal",1,actions,nullptr};
}
extern "C" __declspec(dllexport) const GdiaActionModuleV1* GDIA_ACTION_CALL GDIA_GetActionModuleV1(const GdiaActionHostV1* h){
    if(!h||h->abiVersion!=2||h->size!=sizeof host)return nullptr;
    host=*h;return &module;
}
