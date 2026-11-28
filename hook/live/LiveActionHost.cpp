#include "LiveActionHost.h"
#include "LiveActionAbi.h"
#include "LivePrivateWindows.h"
#include <Windows.h>
#include <wincrypt.h>
#include <boost/property_tree/json_parser.hpp>
#include <boost/property_tree/ptree.hpp>
#include <map>
#include <memory>
#include <sstream>

namespace gdia { namespace live { namespace {
void* GDIA_ACTION_CALL ResolveExport(const wchar_t* module,const char* symbol){
    if(!module||!symbol)return nullptr;auto handle=GetModuleHandleW(module);return handle?reinterpret_cast<void*>(GetProcAddress(handle,symbol)):nullptr;
}
bool HashFile(HANDLE file,std::string& hex){
    LARGE_INTEGER zero={};if(!SetFilePointerEx(file,zero,nullptr,FILE_BEGIN))return false;
    HCRYPTPROV provider=0;HCRYPTHASH hash=0;bool ok=CryptAcquireContextW(&provider,nullptr,nullptr,PROV_RSA_AES,CRYPT_VERIFYCONTEXT)&&CryptCreateHash(provider,CALG_SHA_256,0,0,&hash);
    BYTE buffer[65536],digest[32];DWORD read=0,size=sizeof digest;
    while(ok&&ReadFile(file,buffer,sizeof buffer,&read,nullptr)&&read)ok=CryptHashData(hash,buffer,read,0)!=FALSE;
    if(ok)ok=GetLastError()==ERROR_SUCCESS&&CryptGetHashParam(hash,HP_HASHVAL,digest,&size,0)&&size==32;
    if(ok){static const char d[]="0123456789abcdef";for(BYTE b:digest){hex+=d[b>>4];hex+=d[b&15];}}
    if(hash)CryptDestroyHash(hash);if(provider)CryptReleaseContext(provider,0);return ok;
}
bool Name(const std::string& value){if(value.empty()||value.size()>64)return false;for(char c:value)if(!((c>='a'&&c<='z')||(c>='0'&&c<='9')||c=='.'||c=='_'||c=='-'))return false;return true;}
} 

struct ActionHost::State{
    struct Loaded{HMODULE handle=nullptr;const GdiaActionModuleV1* module=nullptr;};
    std::wstring root;ResolveItemCallback resolveItem=nullptr;void* (*engine)()=nullptr;void* (*player)()=nullptr;
    std::map<std::string,Loaded> modules;std::map<std::string,std::pair<std::string,GdiaInvokeActionV1>> actions;
};
ActionHost::ActionHost():state_(new State){}ActionHost::~ActionHost(){
    for(auto& pair:state_->modules){if(pair.second.module&&pair.second.module->shutdown)pair.second.module->shutdown();if(pair.second.handle)FreeLibrary(pair.second.handle);}delete state_;
}
void ActionHost::Initialize(ResolveItemCallback resolveItem,void* (*engine)(),void* (*player)()){
    state_->resolveItem=resolveItem;state_->engine=engine;state_->player=player;wchar_t root[32768];DWORD n=GetEnvironmentVariableW(L"GDIA_LIVE_INTEGRATION_ROOT",root,32768);
    if(n&&n<32768)state_->root=std::wstring(root)+L"\\modules";
}
bool ActionHost::Available(const std::string& action) const{return action=="agent.load_module"||action=="agent.unload_module"||state_->actions.count(action);}
CommandReply ActionHost::Invoke(const CommandInvocation& value){
    try{
        boost::property_tree::ptree input;std::istringstream stream(value.payload);boost::property_tree::read_json(stream,input);
        if(value.action=="agent.load_module"){
            const auto file=input.get<std::string>("file"),expected=input.get<std::string>("sha256");
            if(file.empty()||file.size()>128||file.find_first_of("/\\:")!=std::string::npos||file.size()<5||file.substr(file.size()-4)!=".dll"||expected.size()!=64||state_->root.empty())return {};
            std::wstring wide(file.begin(),file.end()),path=state_->root+L"\\"+wide;
            if(!PrivateWindowsDirectory(state_->root))return {};
            HANDLE handle=CreateFileW(path.c_str(),GENERIC_READ|READ_CONTROL|FILE_READ_ATTRIBUTES,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
            std::string actual;bool trusted=PrivateWindowsHandle(handle,false)&&HashFile(handle,actual);if(handle!=INVALID_HANDLE_VALUE)CloseHandle(handle);
            if(!trusted||actual!=expected)return {};
            HMODULE library=LoadLibraryExW(path.c_str(),nullptr,LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR|LOAD_LIBRARY_SEARCH_SYSTEM32);if(!library)return {};
            auto get=reinterpret_cast<GdiaGetActionModuleV1>(GetProcAddress(library,"GDIA_GetActionModuleV1"));
            GdiaActionHostV1 host={sizeof host,1,ResolveExport,state_->resolveItem,state_->engine,state_->player};
            const auto module=get?get(&host):nullptr;std::string moduleId=module&&module->moduleId?module->moduleId:"";
            bool valid=module&&module->size==sizeof *module&&module->abiVersion==1&&Name(moduleId)&&module->actionCount&&module->actionCount<=64&&module->actions;
            for(unsigned i=0;valid&&i<module->actionCount;++i){std::string name=module->actions[i].name?module->actions[i].name:"";valid=Name(name)&&module->actions[i].invoke&&!state_->actions.count(name);}
            if(!valid||state_->modules.count(moduleId)){FreeLibrary(library);return {};}
            state_->modules[moduleId]={library,module};for(unsigned i=0;i<module->actionCount;++i)state_->actions[module->actions[i].name]={moduleId,module->actions[i].invoke};
            return {CommandOutcome::Applied,"{\"moduleId\":\""+moduleId+"\"}"};
        }
        if(value.action=="agent.unload_module"){
            auto id=input.get<std::string>("moduleId");auto found=state_->modules.find(id);if(found==state_->modules.end())return {};
            for(auto it=state_->actions.begin();it!=state_->actions.end();)if(it->second.first==id)it=state_->actions.erase(it);else ++it;
            if(found->second.module->shutdown)found->second.module->shutdown();FreeLibrary(found->second.handle);state_->modules.erase(found);return {CommandOutcome::Applied,"{}"};
        }
        auto action=state_->actions.find(value.action);if(action==state_->actions.end())return {};
        char response[4097]={};int result=action->second.second(value.payload.data(),static_cast<unsigned>(value.payload.size()),response,4096);
        if(result<0||result>2||!response[0])return {result==2?CommandOutcome::Uncertain:CommandOutcome::Rejected,""};
        return {result==1?CommandOutcome::Applied:result==2?CommandOutcome::Uncertain:CommandOutcome::Rejected,response};
    }catch(...){return {};}
}
} }
