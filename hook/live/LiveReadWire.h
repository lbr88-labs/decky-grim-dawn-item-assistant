#pragma once
#include "LiveIntegrationCore.h"
#include <cstring>
#include <sstream>
namespace gdia { namespace live {
static const char LiveHookBuild[]="live-v2-reader-1";
static const char LiveGameBuild[]="steam-219990-playtest-26655545";
#pragma pack(push,1)
struct WireRequest {
    char magic[8];std::uint32_t protocol,verb,domain,interval;std::int64_t createdAt;
    char requestId[37],sessionId[37],hashes[5][65];
    std::uint32_t pageIndex;char snapshotId[37];
    char action[65],idempotencyKey[37];std::uint64_t expectedGeneration;std::uint32_t payloadLength;char payload[4097];
};
#pragma pack(pop)
static_assert(sizeof(WireRequest)==4683,"native wire packet ABI");
inline bool WireId(const char* text){
    bool nonzero=false;for(unsigned i=0;i<36;++i){char c=text[i];if(i==8||i==13||i==18||i==23){if(c!='-')return false;}
    else{if(!((c>='0'&&c<='9')||(c>='a'&&c<='f')))return false;nonzero=nonzero||c!='0';}}return text[36]==0&&nonzero;
}
inline bool DecodeWire(const WireRequest& wire,std::size_t size,Request& request){
    if(size!=sizeof wire||std::memcmp(wire.magic,"GDLIVE2",8)||wire.protocol!=2||wire.verb>6||wire.domain>4||!WireId(wire.requestId))return false;
    if(wire.verb!=0&&!WireId(wire.sessionId))return false;
    request.protocol=wire.protocol;request.verb=static_cast<Verb>(wire.verb);request.domain=static_cast<Domain>(wire.domain);
    request.requestId=wire.requestId;request.sessionId=wire.verb?wire.sessionId:"";request.createdAtMs=wire.createdAt;request.intervalMs=wire.interval;
    if(wire.pageIndex>15||wire.snapshotId[36]!=0)return false;
    if(wire.snapshotId[0]){
        if((wire.verb!=2&&wire.verb!=5)||wire.domain!=3||!wire.pageIndex||!WireId(wire.snapshotId))return false;
    }else if(wire.pageIndex)return false;
    request.pageIndex=wire.pageIndex;request.snapshotId=wire.snapshotId;
    if(wire.action[64]||wire.idempotencyKey[36]||wire.payloadLength>4096||wire.payload[wire.payloadLength])return false;
    if(wire.verb==6){if(!wire.action[0]||!WireId(wire.idempotencyKey)||!wire.expectedGeneration)return false;
        request.action=wire.action;request.idempotencyKey=wire.idempotencyKey;request.expectedGeneration=wire.expectedGeneration;
        request.payload.assign(wire.payload,wire.payloadLength);
    }else if(wire.action[0]||wire.idempotencyKey[0]||wire.expectedGeneration||wire.payloadLength)return false;
    for(unsigned i=0;i<5;++i){if(wire.hashes[i][64]!=0)return false;
        if(wire.verb==1){for(unsigned j=0;j<64;++j){char c=wire.hashes[i][j];if(!((c>='0'&&c<='9')||(c>='a'&&c<='f')))return false;}}
        request.schemaHashes[i]=wire.hashes[i];}
    return true;
}
inline std::string JsonText(const std::string& text){
    std::string out="\"";for(unsigned char c:text){if(c=='\"'||c=='\\'){out+='\\';out+=static_cast<char>(c);}
        else if(c<32){static const char hex[]="0123456789abcdef";out+="\\u00";out+=hex[c>>4];out+=hex[c&15];}
        else out+=static_cast<char>(c);}return out+'\"';
}
inline const char* WireDomain(Domain domain){switch(domain){case Domain::Character:return "character";case Domain::Context:return "context";
    case Domain::Equipment:return "equipment";case Domain::Inventory:return "inventory";case Domain::Vendor:return "vendor";}return "invalid";}
inline const char* WireError(Error error){switch(error){case Error::None:return "not_ready";case Error::InvalidSchema:return "invalid_schema";
    case Error::ProtocolMismatch:return "protocol_mismatch";case Error::UnsupportedBuild:return "unsupported_build";case Error::SchemaMismatch:return "schema_mismatch";
    case Error::UnsupportedCapability:return "unsupported_capability";case Error::SessionMismatch:return "session_mismatch";case Error::NotReady:return "not_ready";
    case Error::Replay:return "replay";case Error::Stale:return "stale";case Error::RateLimit:return "rate_limit";case Error::Backpressure:return "backpressure";case Error::ResyncRequired:return "resync_required";}return "invalid_schema";}
inline std::string WireSnapshot(const Snapshot& value,const std::string& session,const std::string& character,const std::string& snapshotId){
    std::ostringstream out;out<<"{\"protocol\":2,\"hookBuild\":"<<JsonText(LiveHookBuild)<<",\"gameBuild\":"<<JsonText(LiveGameBuild)
        <<",\"sessionId\":"<<JsonText(session)<<",\"characterId\":"<<(character.empty()?"null":JsonText(character))
        <<",\"snapshotId\":"<<JsonText(value.snapshotId.empty()?snapshotId:value.snapshotId)<<",\"generation\":"<<value.generation<<",\"sequence\":"<<value.sequence
        <<",\"capturedAtMs\":"<<value.capturedAtMs<<",\"freshForMs\":2000,\"domain\":"<<JsonText(WireDomain(value.domain))<<",\"data\":";
    if(value.domain==Domain::Context)out<<"{\"worldLoaded\":"<<(value.context.worldLoaded?"true":"false")
        <<",\"mod\":null,\"hardcore\":null,\"difficulty\":null,\"location\":null,\"combat\":null,\"modal\":null,\"saving\":null,\"transferring\":null}";
    else {out<<"{\"items\":[";bool first=true;for(const auto& item:value.inventory){if(!first)out<<',';first=false;
        out<<"{\"itemId\":"<<JsonText(item.itemId)<<",\"fingerprint\":"<<JsonText(item.fingerprint)<<",\"record\":"<<JsonText(item.record)
           <<",\"prefix\":"<<JsonText(item.prefix)<<",\"suffix\":"<<JsonText(item.suffix)<<",\"component\":"<<JsonText(item.component)
           <<",\"augment\":"<<JsonText(item.augment)<<",\"location\":{\"container\":"<<JsonText("bag-"+std::to_string(item.bag))
           <<",\"slot\":"<<item.bag<<",\"x\":"<<item.x<<",\"y\":"<<item.y<<"},\"stack\":"<<item.stack
           <<",\"rarity\":\"unknown\",\"itemType\":\"unknown\",\"flags\":{\"quest\":null,\"bound\":null,\"equipped\":false,\"locked\":null,\"tradeable\":null},\"complete\":false,\"stats\":[],\"skillModifiers\":[]}";
        if(out.tellp()>64000)return {}; }out<<"]}";}
    out<<'}';return out.str();
}
inline std::string EncodeWire(const Request& request,const Result& result,const std::string& session,const std::string& character,
    const std::array<std::string,5>& hashes,const std::string& snapshotId,const std::string& subscriptionId){
    const std::string prefix="{\"protocol\":2,\"requestId\":"+JsonText(request.requestId);
    if(result.error!=Error::None)return prefix+",\"ok\":false,\"error\":{\"code\":"+JsonText(WireError(result.error))+"}}";
    std::ostringstream out;out<<prefix<<",\"ok\":true,\"result\":";
    if(request.verb==Verb::Discover){
        out<<"{\"protocolMin\":2,\"protocolMax\":2,\"hookBuild\":"<<JsonText(LiveHookBuild)<<",\"gameBuild\":"<<JsonText(LiveGameBuild)
        <<",\"sessionId\":"<<JsonText(session)<<",\"schemaHashes\":{";
        for(unsigned i=0;i<5;++i){if(i)out<<',';out<<JsonText(WireDomain(static_cast<Domain>(i)))<<':'<<JsonText(hashes[i]);}
        out<<"},\"limits\":{\"maxPayloadBytes\":65536,\"maxItems\":256,\"maxSubscriptions\":1,\"maxQueuedEvents\":8,\"minIntervalMs\":250,\"maxAgeMs\":2000},\"capabilities\":[";
        for(unsigned i=0;i<5;++i){if(i)out<<',';bool available=(i==1&&result.contextAvailable)||(i==3&&result.inventoryAvailable);
            out<<"{\"id\":"<<JsonText(WireDomain(static_cast<Domain>(i)))<<",\"available\":"<<(available?"true":"false")
               <<",\"reason\":"<<JsonText(available?"":"unqualified_domain")<<",\"verbs\":"<<(available?"[\"snapshot\",\"subscribe\"]":"[]")<<",\"authorization\":\"read_only\"}";}
        out<<"]}";
    }else if(request.verb==Verb::Negotiate)out<<"{\"protocol\":2,\"sessionId\":"<<JsonText(session)<<'}';
    else if(request.verb==Verb::Subscribe)out<<"{\"subscriptionId\":"<<JsonText(subscriptionId)<<'}';
    else if(request.verb==Verb::Poll){out<<'[';bool first=true;for(const auto& event:result.events){if(!first)out<<',';first=false;
        out<<"{\"subscriptionId\":"<<JsonText(subscriptionId)<<",\"kind\":"<<JsonText(event.overflow?"overflow":"snapshot");
        if(!event.overflow){auto snapshot=WireSnapshot(event.snapshot,session,character,snapshotId);if(snapshot.empty())return prefix+",\"ok\":false,\"error\":{\"code\":\"backpressure\"}}";
            out<<",\"snapshot\":"<<snapshot;}out<<'}';}out<<']';
    }else if(request.verb==Verb::Invoke){const char* outcome=result.commandOutcome==CommandOutcome::Applied?"applied":result.commandOutcome==CommandOutcome::Uncertain?"uncertain":"rejected";
        out<<"{\"outcome\":"<<JsonText(outcome)<<",\"payload\":"<<(result.commandPayload.empty()?"null":result.commandPayload)<<'}';
    }else{auto snapshot=WireSnapshot(result.snapshot,session,character,snapshotId);if(snapshot.empty())return prefix+",\"ok\":false,\"error\":{\"code\":\"backpressure\"}}";
        if(result.snapshot.domain==Domain::Inventory)out<<"{\"pageIndex\":"<<result.pageIndex<<",\"pageCount\":"<<result.pageCount<<",\"snapshot\":"<<snapshot<<'}';
        else out<<snapshot;}
    out<<'}';auto encoded=out.str();if(encoded.size()>65536)return prefix+",\"ok\":false,\"error\":{\"code\":\"backpressure\"}}";return encoded;
}
} }
