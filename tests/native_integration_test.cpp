#include "LiveIntegrationCore.h"
#include <cassert>
#include <iostream>

using namespace gdia::live;
const std::string session = "72c52d16-7bc6-4dce-ae6d-e66972024c4a";

struct Reader : ContextReader {
    unsigned reads = 0;
    bool Read(Context& out) override { ++reads; out.worldLoaded = true; return true; }
};

struct Inventory : InventoryReader {
    bool Read(std::vector<InventoryDescriptor>& out) override {
        InventoryDescriptor item; item.itemId="11111111-1111-1111-1111-111111111111";
        item.fingerprint=std::string(64,'f'); item.record="records/items/materia/a.dbr"; item.stack=3;
        out={item}; return true;
    }
};

struct Commands : CommandExecutor {
    unsigned calls=0;
    bool Available(const std::string& action) const override {
        return action=="test.echo";
    }
    CommandReply Invoke(const CommandInvocation& value) override {
        ++calls; assert(value.action=="test.echo"&&value.payload=="{\"ok\":true}");
        return {CommandOutcome::Applied,"{\"echo\":true}"};
    }
};

Request request(Verb verb, unsigned id, std::int64_t now = 1000) {
    Request result;
    result.verb = verb;
    result.requestId = "210848ac-e459-4e4e-8362-" + std::string(11, '0') + char('0' + id);
    result.sessionId = session;
    result.createdAtMs = now;
    result.schemaHashes.fill(std::string(64, 'a'));
    return result;
}

int main() {
    Reader reader;
    Inventory inventory;
    Commands commands;
    Core disabled(session, false, nullptr);
    assert(disabled.Dispatch(request(Verb::Discover, 1), 1000).error == Error::None);
    assert(!disabled.Dispatch(request(Verb::Discover, 2), 1000).contextAvailable);
    assert(disabled.Dispatch(request(Verb::Negotiate, 3), 1000).error == Error::UnsupportedBuild);

    Core core(session, true, &reader, request(Verb::Discover, 1).schemaHashes, &inventory, &commands);
    auto bad = request(Verb::Negotiate, 1);
    bad.schemaHashes[0] = std::string(64, 'b');
    assert(core.Dispatch(bad, 1000).error == Error::SchemaMismatch);
    assert(core.Dispatch(request(Verb::Snapshot, 2), 1000).error == Error::NotReady);
    assert(core.Dispatch(request(Verb::Negotiate, 3), 1000).error == Error::None);
    auto read = request(Verb::Snapshot, 4);
    auto result = core.Dispatch(read, 1000);
    assert(result.error == Error::None && result.snapshot.context.worldLoaded);
    assert(result.snapshot.sequence == 1 && result.snapshot.generation == 1);
    assert(core.Dispatch(read, 1000).error == Error::Replay);
    assert(reader.reads == 1);
    auto stale = request(Verb::Snapshot, 5, -5000);
    assert(core.Dispatch(stale, 1000).error == Error::Stale);
    auto wrong = request(Verb::Snapshot, 5);
    wrong.sessionId = "0xdeadbeef";
    assert(core.Dispatch(wrong, 1000).error == Error::SessionMismatch);
    auto unknown = request(Verb::Snapshot, 5);
    unknown.requestId = "210848ac-e459-4e4e-8362-200000000005";
    unknown.domain = static_cast<Domain>(99);
    assert(core.Dispatch(unknown, 1000).error == Error::UnsupportedCapability);
    auto mutation = request(static_cast<Verb>(99), 5);
    mutation.requestId = "210848ac-e459-4e4e-8362-300000000005";
    assert(core.Dispatch(mutation, 1000).error == Error::UnsupportedCapability);
    assert(reader.reads == 1);
    auto subscribe = request(Verb::Subscribe, 5);
    subscribe.requestId = "210848ac-e459-4e4e-8362-400000000005";
    subscribe.intervalMs = 1;
    assert(core.Dispatch(subscribe, 1000).error == Error::RateLimit);
    subscribe.requestId = request(Verb::Subscribe, 6).requestId;
    subscribe.intervalMs = 250;
    assert(core.Dispatch(subscribe, 1000).error == Error::None);
    for (int i = 0; i < 12; ++i) core.Tick(1250 + i * 250);
    auto events = core.Dispatch(request(Verb::Poll, 7, 4000), 4000);
    assert(events.events.size() == 1 && events.events[0].overflow);
    core.Tick(4250);
    assert(core.Dispatch(request(Verb::Poll, 8, 4250), 4250).events.empty());
    assert(core.Dispatch(request(Verb::Resync, 9, 4250), 4250).error == Error::None);
    core.Tick(4500);
    auto event = core.Dispatch(request(Verb::Poll, 0, 4500), 4500);
    assert(event.events.size() == 1 && !event.events[0].overflow);
    core.InvalidateWorld();
    auto reset = request(Verb::Resync, 1, 5000);
    reset.requestId = "210848ac-e459-4e4e-8362-100000000001";
    auto snapshot = core.Dispatch(reset, 5000).snapshot;
    assert(snapshot.generation == 2 && snapshot.sequence == 1);

    auto invoke=request(Verb::Invoke,3,5000);invoke.requestId="210848ac-e459-4e4e-8362-500000000003";
    invoke.action="test.echo";invoke.payload="{\"ok\":true}";invoke.expectedGeneration=2;
    invoke.idempotencyKey="22222222-2222-2222-2222-222222222222";
    auto invoked=core.Dispatch(invoke,5000);
    assert(invoked.error==Error::None&&invoked.commandOutcome==CommandOutcome::Applied&&
           invoked.commandPayload=="{\"echo\":true}"&&commands.calls==1);
    auto staleInvoke=invoke;staleInvoke.requestId="210848ac-e459-4e4e-8362-500000000004";
    staleInvoke.expectedGeneration=1;
    assert(core.Dispatch(staleInvoke,5000).error==Error::ResyncRequired&&commands.calls==1);
    std::cout << "native integration: all assertions passed\n";
}
