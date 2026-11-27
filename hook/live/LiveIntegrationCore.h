#pragma once
// Portable, read-only protocol core. Called only by a future validated game-thread adapter.
// No pointers, game addresses, free-form commands or gameplay policy cross this boundary.
#include <array>
#include <cstdint>
#include <deque>
#include <string>
#include <vector>

namespace gdia { namespace live {

enum class Domain { Character, Context, Equipment, Inventory, Vendor };
enum class Verb { Discover, Negotiate, Snapshot, Subscribe, Poll, Resync };
enum class Error { None, InvalidSchema, ProtocolMismatch, UnsupportedBuild, SchemaMismatch,
    UnsupportedCapability, SessionMismatch, NotReady, Replay, Stale, RateLimit, Backpressure };
struct Context { bool worldLoaded = false; }; // Remaining context fields stay unknown in the wire adapter.
struct Snapshot {
    std::uint64_t generation = 0, sequence = 0;
    std::int64_t capturedAtMs = 0;
    Context context;
};
struct Event { bool overflow = false; Snapshot snapshot; };
struct Request {
    unsigned protocol = 2;
    Verb verb = Verb::Discover;
    Domain domain = Domain::Context;
    std::string requestId, sessionId;
    std::int64_t createdAtMs = 0;
    unsigned intervalMs = 250;
    std::array<std::string, 5> schemaHashes;
};
struct Result {
    Error error = Error::None;
    bool contextAvailable = false;
    Snapshot snapshot;
    std::vector<Event> events;
};

class ContextReader {
public:
    virtual ~ContextReader() = default;
    virtual bool Read(Context& out) = 0;
};

class Core {
public:
    Core(std::string session, bool supportedBuild, ContextReader* reader,
         std::array<std::string, 5> hashes = {})
        : session_(session), supported_(supportedBuild && Opaque(session)), reader_(reader), hashes_(hashes) {}

    Result Dispatch(const Request& request, std::int64_t now) {
        Result result;
        if (request.protocol != 2) return Failure(Error::ProtocolMismatch);
        if (!Opaque(request.requestId)) return Failure(Error::InvalidSchema);
        if (now < 0 || request.createdAtMs < 0 || request.createdAtMs > now || now - request.createdAtMs > 2000)
            return Failure(Error::Stale);
        for (const auto& seen : seen_) if (seen == request.requestId) return Failure(Error::Replay);
        // Refuse excess requests rather than evicting still-replayable IDs.
        if (seen_.size() >= 64) return Failure(Error::Backpressure);
        seen_.push_back(request.requestId);
        if (request.verb == Verb::Discover) {
            result.contextAvailable = supported_ && reader_ != nullptr;
            return result;
        }
        if (!supported_) return Failure(Error::UnsupportedBuild);
        if (request.sessionId != session_) return Failure(Error::SessionMismatch);
        if (request.verb == Verb::Negotiate) {
            if (request.schemaHashes != hashes_) return Failure(Error::SchemaMismatch);
            negotiated_ = true;
            return result;
        }
        if (!negotiated_) return Failure(Error::NotReady);
        if (request.verb == Verb::Poll) {
            result.events.assign(queue_.begin(), queue_.end());
            queue_.clear();
            return result;
        }
        if (request.domain != Domain::Context || reader_ == nullptr)
            return Failure(Error::UnsupportedCapability);
        switch (request.verb) {
        case Verb::Snapshot:
        case Verb::Resync:
            if (!Capture(now, result.snapshot)) return Failure(Error::NotReady);
            if (request.verb == Verb::Resync) {
                queue_.clear(); needsResync_ = false; lastPublish_ = now;
            }
            return result;
        case Verb::Subscribe:
            if (request.intervalMs < 250 || request.intervalMs > 60000) return Failure(Error::RateLimit);
            if (subscribed_) return Failure(Error::Backpressure);
            subscribed_ = true; interval_ = request.intervalMs; lastPublish_ = now;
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
        if (Capture(now, snapshot)) queue_.push_back(Event{false, snapshot});
    }

    void InvalidateWorld() {
        ++generation_; sequence_ = 0;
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
    bool Capture(std::int64_t now, Snapshot& snapshot) {
        if (!reader_ || !reader_->Read(snapshot.context)) return false;
        snapshot.generation = generation_; snapshot.sequence = ++sequence_; snapshot.capturedAtMs = now;
        return true;
    }
    void Overflow() { queue_.clear(); queue_.push_back(Event{true, {}}); needsResync_ = true; }
    std::string session_;
    bool supported_, negotiated_ = false, subscribed_ = false, needsResync_ = false;
    ContextReader* reader_;
    std::array<std::string, 5> hashes_;
    std::vector<std::string> seen_;
    std::deque<Event> queue_;
    std::uint64_t generation_ = 1, sequence_ = 0;
    std::int64_t lastPublish_ = 0;
    unsigned interval_ = 250;
};

} }
