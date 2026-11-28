#pragma once
// Portable, read-only protocol core. Called only by a future validated game-thread adapter.
// No pointers, game addresses, free-form commands or gameplay policy cross this boundary.
#include <array>
#include <cstdint>
#include <deque>
#include <string>
#include <vector>
#include <cstdio>
#include <algorithm>

namespace gdia { namespace live {

enum class Domain { Character, Context, Equipment, Inventory, Vendor };
enum class Verb { Discover, Negotiate, Snapshot, Subscribe, Poll, Resync, Invoke };
enum class Error { None, InvalidSchema, ProtocolMismatch, UnsupportedBuild, SchemaMismatch,
    UnsupportedCapability, SessionMismatch, NotReady, Replay, Stale, RateLimit, Backpressure, ResyncRequired };
struct Context { bool worldLoaded = false; }; // Remaining context fields stay unknown in the wire adapter.
struct InventoryDescriptor {
    std::string itemId,fingerprint,record,prefix,suffix,component,augment;
    unsigned bag=0,x=0,y=0,stack=0;
};
struct Snapshot {
    std::uint64_t generation = 0, sequence = 0;
    std::int64_t capturedAtMs = 0;
    Context context;
    Domain domain=Domain::Context;
    std::vector<InventoryDescriptor> inventory;
    std::string snapshotId;
};
struct Event { bool overflow = false; Snapshot snapshot; };
enum class CommandOutcome { Rejected, Applied, Uncertain };
struct CommandInvocation { std::string action,payload,idempotencyKey; };
struct CommandReply { CommandOutcome outcome=CommandOutcome::Rejected;std::string payload; };
struct Request {
    unsigned protocol = 2;
    Verb verb = Verb::Discover;
    Domain domain = Domain::Context;
    std::string requestId, sessionId;
    std::int64_t createdAtMs = 0;
    unsigned intervalMs = 250;
    unsigned pageIndex=0;
    std::string snapshotId;
    std::string action,payload,idempotencyKey;
    std::uint64_t expectedGeneration=0;
    std::array<std::string, 5> schemaHashes;
};
struct Result {
    Error error = Error::None;
    bool contextAvailable = false;
    bool inventoryAvailable = false;
    Snapshot snapshot;
    std::vector<Event> events;
    unsigned pageIndex=0,pageCount=1;
    CommandOutcome commandOutcome=CommandOutcome::Rejected;
    std::string commandPayload;
};

class ContextReader {
public:
    virtual ~ContextReader() = default;
    virtual bool Read(Context& out) = 0;
};
class InventoryReader {
public:
    virtual ~InventoryReader()=default;
    virtual bool Read(std::vector<InventoryDescriptor>& out)=0;
};
class CommandExecutor {
public:
    virtual ~CommandExecutor()=default;
    virtual bool Available(const std::string& action) const=0;
    virtual CommandReply Invoke(const CommandInvocation& value)=0;
};

class Core {
public:
    Core(std::string session, bool supportedBuild, ContextReader* reader,
         std::array<std::string, 5> hashes = {}, InventoryReader* inventory=nullptr,CommandExecutor* commands=nullptr)
        : session_(session), supported_(supportedBuild && Opaque(session)), reader_(reader), inventory_(inventory), commands_(commands), hashes_(hashes) {}

    Result Dispatch(const Request& request, std::int64_t now) {
        Result result;
        if (request.protocol != 2) return Failure(Error::ProtocolMismatch);
        if (!Opaque(request.requestId)) return Failure(Error::InvalidSchema);
        if (now < 0 || request.createdAtMs < 0 || request.createdAtMs > now || now - request.createdAtMs > 2000)
            return Failure(Error::Stale);
        while(!seen_.empty()&&now>=seen_.front().second&&now-seen_.front().second>2000)seen_.pop_front();
        for (const auto& seen : seen_) if (seen.first == request.requestId) return Failure(Error::Replay);
        // Retain every still-replayable ID; expired requests are independently stale.
        if (seen_.size() >= 64) return Failure(Error::Backpressure);
        seen_.push_back({request.requestId, request.createdAtMs});
        if (request.verb == Verb::Discover) {
            result.contextAvailable = supported_ && reader_ != nullptr;
            result.inventoryAvailable = supported_ && inventory_ != nullptr;
            return result;
        }
        if (!supported_) return Failure(Error::UnsupportedBuild);
        if (request.sessionId != session_) return Failure(Error::SessionMismatch);
        if (request.verb == Verb::Negotiate) {
            if (request.schemaHashes != hashes_) return Failure(Error::SchemaMismatch);
            negotiated_ = true;subscribed_=false;queue_.clear();needsResync_=false;inventorySnapshot_=Snapshot{};nextPage_=0;
            return result;
        }
        if (!negotiated_) return Failure(Error::NotReady);
        if(request.verb==Verb::Invoke)return Invoke(request);
        if (request.verb == Verb::Poll) {
            result.events.assign(queue_.begin(), queue_.end());
            queue_.clear();
            return result;
        }
        if (!((request.domain == Domain::Context && reader_ != nullptr)||
              (request.domain == Domain::Inventory && inventory_ != nullptr)))
            return Failure(Error::UnsupportedCapability);
        switch (request.verb) {
        case Verb::Snapshot:
        case Verb::Resync:
            if(request.domain==Domain::Inventory) {
                result=InventoryPage(request,now);if(result.error!=Error::None)return result;
            }else {
                if(request.pageIndex||!request.snapshotId.empty())return Failure(Error::InvalidSchema);
                if (!Capture(request.domain, now, result.snapshot)) return Failure(Error::NotReady);
            }
            if (request.verb == Verb::Resync && request.pageIndex==0) {
                queue_.clear(); needsResync_ = false; lastPublish_ = now;
            }
            return result;
        case Verb::Subscribe:
            if (request.intervalMs < 250 || request.intervalMs > 60000) return Failure(Error::RateLimit);
            if (subscribed_) return Failure(Error::Backpressure);
            subscribed_ = true; subscribedDomain_=request.domain; interval_ = request.intervalMs; lastPublish_ = now;
            return result;
        default: return Failure(Error::UnsupportedCapability);
        }
    }

    void Tick(std::int64_t now) {
        if (!negotiated_ || !subscribed_ || needsResync_ || now < lastPublish_ ||
                now - lastPublish_ < interval_) return;
        lastPublish_ = now;
        if (queue_.size() >= 8) { Overflow(); return; }
        Snapshot snapshot;
        if (Capture(subscribedDomain_, now, snapshot)) {
            if(snapshot.domain==Domain::Inventory&&snapshot.inventory.size()>16){
                bool same=snapshot.inventory.size()==inventorySnapshot_.inventory.size();
                for(std::size_t i=0;same&&i<snapshot.inventory.size();++i){const auto& a=snapshot.inventory[i];const auto& b=inventorySnapshot_.inventory[i];
                    same=a.itemId==b.itemId&&a.fingerprint==b.fingerprint&&a.stack==b.stack&&a.bag==b.bag&&a.x==b.x&&a.y==b.y;}
                if(!same)Overflow();
            }else queue_.push_back(Event{false,snapshot});
        }
    }

    void InvalidateWorld() {
        ++generation_; sequence_.fill(0);inventorySnapshot_=Snapshot{};nextPage_=0;
        if (subscribed_) Overflow();
    }

private:
    static Result Failure(Error error) { Result result; result.error = error; return result; }
    static bool Opaque(const std::string& value) {
        if (value.size() != 36) return false;
        bool nonzero = false;
        for (std::size_t i = 0; i < value.size(); ++i) {
            const char c = value[i];
            if (i == 8 || i == 13 || i == 18 || i == 23) { if (c != '-') return false; }
            else {
                if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
                nonzero = nonzero || c != '0';
            }
        }
        return nonzero;
    }
    bool Capture(Domain domain, std::int64_t now, Snapshot& snapshot) {
        if(domain==Domain::Context) { if(!reader_||!reader_->Read(snapshot.context))return false; }
        else if(domain==Domain::Inventory) { if(!inventory_||!inventory_->Read(snapshot.inventory)||snapshot.inventory.size()>256)return false; }
        else return false;
        snapshot.domain=domain;
        snapshot.generation = generation_; snapshot.sequence = ++sequence_[static_cast<unsigned>(domain)]; snapshot.capturedAtMs = now;
        return true;
    }
    Result InventoryPage(const Request& request,std::int64_t now){
        Result result;
        if(request.snapshotId.empty()){
            if(request.pageIndex)return Failure(Error::InvalidSchema);
            Snapshot captured;if(!Capture(Domain::Inventory,now,captured))return Failure(Error::NotReady);
            char suffix[13];std::snprintf(suffix,sizeof suffix,"%012llx",static_cast<unsigned long long>(++snapshotCounter_));
            captured.snapshotId=session_.substr(0,24)+suffix;
            inventorySnapshot_=captured;nextPage_=0;
        }else if(request.snapshotId!=inventorySnapshot_.snapshotId||request.pageIndex!=nextPage_||
                 inventorySnapshot_.generation!=generation_)return Failure(Error::ResyncRequired);
        if(now<inventorySnapshot_.capturedAtMs||now-inventorySnapshot_.capturedAtMs>2000){inventorySnapshot_=Snapshot{};return Failure(Error::Stale);}
        result.pageCount=static_cast<unsigned>((inventorySnapshot_.inventory.size()+15)/16);if(!result.pageCount)result.pageCount=1;
        if(request.pageIndex>=result.pageCount)return Failure(Error::ResyncRequired);
        result.pageIndex=request.pageIndex;result.snapshot=inventorySnapshot_;
        const auto begin=inventorySnapshot_.inventory.begin()+request.pageIndex*16;
        const auto end=inventorySnapshot_.inventory.begin()+(std::min)(inventorySnapshot_.inventory.size(),static_cast<std::size_t>((request.pageIndex+1)*16));
        result.snapshot.inventory.assign(begin,end);nextPage_=request.pageIndex+1;return result;
    }
    Result Invoke(const Request& request){
        if(!commands_||!ActionName(request.action)||!commands_->Available(request.action)||
           !Opaque(request.idempotencyKey)||request.payload.size()>4096)return Failure(Error::UnsupportedCapability);
        if(request.expectedGeneration!=generation_)return Failure(Error::ResyncRequired);
        CommandInvocation value{request.action,request.payload,request.idempotencyKey};
        Result result;auto reply=commands_->Invoke(value);result.commandOutcome=reply.outcome;result.commandPayload=reply.payload;
        if(result.commandPayload.size()>60000)return Failure(Error::Backpressure);
        return result;
    }
    static bool ActionName(const std::string& value){
        if(value.empty()||value.size()>64)return false;
        for(char c:value){if(!((c>='a'&&c<='z')||(c>='0'&&c<='9')||c=='.'||c=='_'||c=='-'))return false;}
        return true;
    }
    void Overflow() { queue_.clear(); queue_.push_back(Event{true, {}}); needsResync_ = true; }
    std::string session_;
    bool supported_, negotiated_ = false, subscribed_ = false, needsResync_ = false;
    ContextReader* reader_;
    InventoryReader* inventory_;
    CommandExecutor* commands_;
    Domain subscribedDomain_=Domain::Context;
    std::array<std::string, 5> hashes_;
    std::deque<std::pair<std::string,std::int64_t>> seen_;
    std::deque<Event> queue_;
    std::uint64_t generation_ = 1,snapshotCounter_=0;
    std::array<std::uint64_t,5> sequence_={{0,0,0,0,0}};
    Snapshot inventorySnapshot_;
    unsigned nextPage_=0;
    std::int64_t lastPublish_ = 0;
    unsigned interval_ = 250;
};

} }
