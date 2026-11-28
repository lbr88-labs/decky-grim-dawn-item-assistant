#include "LiveActionHost.h"
#include "LiveActionAbi.h"
#include "LivePrivateWindows.h"
#include <Windows.h>
#include <wincrypt.h>
#include <map>
#include <set>
#include <vector>

namespace gdia { namespace live { namespace {
void* GDIA_ACTION_CALL ResolveExport(const wchar_t* module,const char* symbol){
    if(!module||!symbol)return nullptr;auto handle=GetModuleHandleW(module);return handle?reinterpret_cast<void*>(GetProcAddress(handle,symbol)):nullptr;
}
bool HashFile(HANDLE file,std::string& hex){
    LARGE_INTEGER zero={};if(!SetFilePointerEx(file,zero,nullptr,FILE_BEGIN))return false;
    HCRYPTPROV provider=0;HCRYPTHASH hash=0;bool ok=CryptAcquireContextW(&provider,nullptr,nullptr,PROV_RSA_AES,CRYPT_VERIFYCONTEXT)&&CryptCreateHash(provider,CALG_SHA_256,0,0,&hash);
    BYTE buffer[65536],digest[32];DWORD read=0,size=sizeof digest;
    while(ok){if(!ReadFile(file,buffer,sizeof buffer,&read,nullptr)){ok=false;break;}if(!read)break;ok=CryptHashData(hash,buffer,read,0)!=FALSE;}
    if(ok)ok=CryptGetHashParam(hash,HP_HASHVAL,digest,&size,0)&&size==32;
    if(ok){static const char d[]="0123456789abcdef";for(BYTE b:digest){hex+=d[b>>4];hex+=d[b&15];}}
    if(hash)CryptDestroyHash(hash);if(provider)CryptReleaseContext(provider,0);return ok;
}
bool Name(const std::string& value){
    if(value.empty()||value.size()>64)return false;
    for(char c:value){if(!((c>='a'&&c<='z')||(c>='0'&&c<='9')||c=='.'||c=='_'||c=='-'))return false;}
    return true;
}
bool ManagementAction(const std::string& name){
    return name=="agent.load_module" || name=="agent.unload_module" || name=="agent.list_modules";
}
bool JsonString(const std::string& json,const std::string& key,std::string& value){
    const std::string field="\""+key+"\"";auto at=json.find(field);if(at==std::string::npos||json.find(field,at+field.size())!=std::string::npos)return false;
    at=json.find(':',at+field.size());if(at==std::string::npos)return false;at=json.find('"',at+1);if(at==std::string::npos)return false;
    auto end=json.find('"',at+1);if(end==std::string::npos||json.find('\\',at+1)<end)return false;value=json.substr(at+1,end-at-1);return true;
}
} 

struct ActionHost::State{
    struct Loaded{HMODULE handle=nullptr;const GdiaActionModuleV1* module=nullptr;};
    std::wstring root;void* (*engine)()=nullptr;void* (*player)()=nullptr;void* (*resolveObject)(std::uint32_t)=nullptr;
    std::map<std::string,Loaded> modules;std::map<std::string,std::pair<std::string,GdiaInvokeActionV1>> actions;
};
ActionHost::ActionHost():state_(new State){}ActionHost::~ActionHost(){
    for(auto& pair:state_->modules){if(pair.second.module&&pair.second.module->shutdown)pair.second.module->shutdown();if(pair.second.handle)FreeLibrary(pair.second.handle);}delete state_;
}
void ActionHost::Initialize(void* (*engine)(),void* (*player)(),void* (*resolveObject)(std::uint32_t)){
    state_->engine=engine;state_->player=player;state_->resolveObject=resolveObject;wchar_t root[32768];DWORD n=GetEnvironmentVariableW(L"GDIA_LIVE_INTEGRATION_ROOT",root,32768);
    if(n&&n<32768)state_->root=std::wstring(root)+L"\\modules";
}
bool ActionHost::Available(const std::string& action) const{return ManagementAction(action)||state_->actions.count(action);}
CommandReply ActionHost::Invoke(const CommandInvocation& value){
    try{
        if(value.action=="agent.list_modules"){
            if(value.payload!="{}")return {};
            std::string result="{\"modules\":[";
            bool first=true;
            for(const auto& entry:state_->modules){
                if(!first)result+=',';
                first=false;
                result+="{\"id\":\""+entry.first+"\",\"actions\":[";
                const auto module=entry.second.module;
                for(unsigned i=0;i<module->actionCount;++i){
                    if(i)result+=',';
                    result+='"';
                    result+=module->actions[i].name;
                    result+='"';
                }
                result+="]}";
                if(result.size()>59998)return {};
            }
            return {CommandOutcome::Applied,result+"]}"};
        }
        if(value.action=="agent.load_module"){
            std::string file,expected;if(!JsonString(value.payload,"file",file)||!JsonString(value.payload,"sha256",expected))return {};
            if(file.empty()||file.size()>128||file.find_first_of("/\\:")!=std::string::npos||file.size()<5||file.substr(file.size()-4)!=".dll"||expected.size()!=64||state_->root.empty())return {};
            std::wstring wide(file.begin(),file.end()),path=state_->root+L"\\"+wide;
            if(!PrivateWindowsDirectory(state_->root))return {};
            HANDLE handle=CreateFileW(path.c_str(),GENERIC_READ|READ_CONTROL|FILE_READ_ATTRIBUTES,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
            std::string actual;bool trusted=OwnedWindowsFile(handle)&&HashFile(handle,actual);if(handle!=INVALID_HANDLE_VALUE)CloseHandle(handle);
            if(!trusted||actual!=expected)return {};
            HMODULE library=LoadLibraryExW(path.c_str(),nullptr,LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR|LOAD_LIBRARY_SEARCH_SYSTEM32);if(!library)return {};
            auto get=reinterpret_cast<GdiaGetActionModuleV1>(GetProcAddress(library,"GDIA_GetActionModuleV1"));
            GdiaActionHostV1 host={sizeof host,2,ResolveExport,state_->engine,state_->player,state_->resolveObject};
            const auto module=get?get(&host):nullptr;std::string moduleId=module&&module->moduleId?module->moduleId:"";
            bool valid=module&&module->size==sizeof *module&&module->abiVersion==2&&Name(moduleId)&&module->actionCount&&module->actionCount<=64&&module->actions;
            std::set<std::string> declared;
            for(unsigned i=0;valid&&i<module->actionCount;++i){std::string name=module->actions[i].name?module->actions[i].name:"";valid=Name(name)&&!ManagementAction(name)&&declared.insert(name).second&&module->actions[i].invoke&&!state_->actions.count(name);}
            if(!valid||state_->modules.count(moduleId)){FreeLibrary(library);return {};}
            state_->modules[moduleId]={library,module};for(unsigned i=0;i<module->actionCount;++i)state_->actions[module->actions[i].name]={moduleId,module->actions[i].invoke};
            return {CommandOutcome::Applied,"{\"moduleId\":\""+moduleId+"\"}"};
        }
        if(value.action=="agent.unload_module"){
            std::string id;if(!JsonString(value.payload,"moduleId",id))return {};auto found=state_->modules.find(id);if(found==state_->modules.end())return {};
            for(auto it=state_->actions.begin();it!=state_->actions.end();)if(it->second.first==id)it=state_->actions.erase(it);else ++it;
            if(found->second.module->shutdown)found->second.module->shutdown();FreeLibrary(found->second.handle);state_->modules.erase(found);return {CommandOutcome::Applied,"{}"};
        }
        auto action=state_->actions.find(value.action);if(action==state_->actions.end())return {};
        std::vector<char> response(60001);int result=action->second.second(value.payload.data(),static_cast<unsigned>(value.payload.size()),response.data(),60000);
        if(result<0||result>2||!response[0])return {result==2?CommandOutcome::Uncertain:CommandOutcome::Rejected,""};
        return {result==1?CommandOutcome::Applied:result==2?CommandOutcome::Uncertain:CommandOutcome::Rejected,response.data()};
    }catch(...){return {};}
}
} }
