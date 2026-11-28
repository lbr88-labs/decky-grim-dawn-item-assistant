#include "LiveContextReaderCore.h"
#include <cassert>
#include <iostream>

using namespace gdia::live;

int main() {
    ContextTracker tracker;
    Context observed;
    assert(!tracker.Read(100, observed));
    tracker.Observe(true, false, true, 17, 100);
    assert(tracker.Read(100, observed) && observed.worldLoaded);
    assert(tracker.Generation() == 1);
    tracker.Observe(true, false, true, 17, 200);
    assert(tracker.Generation() == 1);
    assert(!tracker.Read(2201, observed));
    assert(!tracker.Read(199, observed));
    tracker.Observe(true, true, true, 17, 300);
    assert(tracker.Read(300, observed) && !observed.worldLoaded);
    assert(tracker.Generation() == 2);
    tracker.Observe(true, false, true, 22, 400);
    assert(tracker.Read(400, observed) && observed.worldLoaded);
    assert(tracker.Generation() == 3);
    tracker.Observe(true, false, true, 23, 500);
    assert(tracker.Generation() == 4); // character change without an unloaded frame
    tracker.Observe(false, false, true, 23, 600);
    assert(tracker.Read(600, observed) && !observed.worldLoaded);
    tracker.Observe(true, false, false, 23, 700);
    assert(tracker.Read(700, observed) && !observed.worldLoaded);
    tracker.Observe(true, false, true, 0, 800);
    assert(tracker.Read(800, observed) && !observed.worldLoaded);
    tracker.Invalidate();
    assert(!tracker.Read(800, observed));
    assert(!MatchContextBuild("wrong", 0x6af77466, 0xae5000));
    assert(!MatchContextBuild("4e259d4f44d11b25086a975881f2a02c16b76c079a4cb3a3496b69b3bc7aa6f3", 0, 0xae5000));
    assert(!MatchContextBuild("4e259d4f44d11b25086a975881f2a02c16b76c079a4cb3a3496b69b3bc7aa6f3", 0x6af77466, 0));
    assert(MatchContextBuild("4e259d4f44d11b25086a975881f2a02c16b76c079a4cb3a3496b69b3bc7aa6f3", 0x6af774a6, 0xae5000));
    assert(MatchContextEngine("b0881e4e2f7bc689871cca2310adb589b35731972412561fe59d05b1cf20b63c", 0x6af7742e, 0x450000));
    assert(!MatchContextEngine("wrong", 0x6af773ee, 0x450000));
    const unsigned char loading[] = {0x0f,0xb6,0x81,0x48,0x6d,0x03,0x00,0xc3};
    assert(MatchContextSignature(ContextExport::Loading, 0x2c2b30, loading, sizeof loading));
    assert(!MatchContextSignature(ContextExport::Loading, 0x2c2b31, loading, sizeof loading));
    assert(!MatchContextSignature(ContextExport::Loading, 0x2c2b30, loading, sizeof loading - 1));
    unsigned char changed[] = {0x0f,0xb6,0x81,0x10,0x6d,0x03,0x00,0xc3};
    assert(!MatchContextSignature(ContextExport::Loading, 0x2c2b30, changed, sizeof changed));
    assert(!MatchContextSignature(static_cast<ContextExport>(99), 0, loading, sizeof loading));
    std::cout << "native context reader: all assertions passed\n";
}
