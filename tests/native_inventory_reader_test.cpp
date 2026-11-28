#include "LiveInventoryReaderCore.h"
#include "LiveIntegrationCore.h"
#include "LiveReadWire.h"
#include <cassert>
#include <cstring>
#include <iostream>
#include <map>
using namespace gdia::live;
struct Memory : InventoryMemory {
    std::map<std::uintptr_t, unsigned char> bytes;
    std::map<unsigned, std::uintptr_t> objects;
    template<class T> void Put(std::uintptr_t at, const T& value) {
        const auto* p = reinterpret_cast<const unsigned char*>(&value);
        for (std::size_t i=0;i<sizeof value;++i) bytes[at+i]=p[i];
    }
    void Zero(std::uintptr_t at, std::size_t size) { for(std::size_t i=0;i<size;++i) bytes[at+i]=0; }
    bool Read(std::uintptr_t at, void* out, std::size_t size) override {
        auto* p=static_cast<unsigned char*>(out);
        for(std::size_t i=0;i<size;++i) { auto f=bytes.find(at+i); if(f==bytes.end())return false;p[i]=f->second; }
        return true;
    }
    std::uintptr_t Resolve(unsigned id) override { return objects[id]; }
};
static void Fixture(Memory& m) {
    const std::uintptr_t player=0x10000, ids=0x20000, sacks=0x30000, sack=0x40000, head=0x50000, node=0x60000,item=0x70000;
    m.Put(player+0xd88, ids);m.Put(player+0xd90,ids+4);m.Put(player+0xd98,ids+4);m.Put(ids,42u);
    m.Put(player+0x5d0,std::uintptr_t(0));m.Put(player+0x5d8,std::uintptr_t(0));m.Put(player+0x5e0,std::uintptr_t(0));
    const std::uintptr_t primarySack=0x41000,emptyHead=0x51000;m.Put(player+0xda0,primarySack);
    m.Put(primarySack+0x20,emptyHead);m.Put(primarySack+0x28,std::uint64_t(0));
    m.Zero(emptyHead,0x30);m.Put(emptyHead+8,emptyHead);m.Put(emptyHead+0x19,static_cast<unsigned char>(1));
    m.Put(player+0x4820,sacks);m.Put(player+0x4828,sacks+8);m.Put(player+0x4830,sacks+8);m.Put(sacks,sack);
    m.Put(sack+0x20,head);m.Put(sack+0x28,std::uint64_t(1));m.Zero(head,0x30);m.Put(head,node);m.Put(head+8,node);m.Put(head+0x10,node);m.Put(head+0x19,static_cast<unsigned char>(1));
    m.Zero(node,0x30);m.Put(node,head);m.Put(node+8,head);m.Put(node+0x10,head);m.Put(node+0x1c,42u);
    m.Put(node+0x20,16.f);m.Put(node+0x24,32.f);m.Put(node+0x28,16.f);m.Put(node+0x2c,16.f);
    m.objects[42]=item;m.Zero(item+0x538,0x190);m.Put(item+0x538,42u);
    const char record[]="items/a.dbr";for(std::size_t i=0;i<sizeof record;++i)m.Put(item+0x540+i,record[i]);
    m.Put(item+0x550,std::uint64_t(11));m.Put(item+0x558,std::uint64_t(15));m.Put(item+0x6b0,3u);
    for(unsigned offset: {0x28u,0x48u,0x70u,0x90u,0xb0u,0xd8u,0x100u,0x120u,0x140u})m.Put(item+0x538+offset+0x18,std::uint64_t(15));
}
int main() {
    Memory memory;Fixture(memory);const auto before=memory.bytes;
    std::vector<InventoryItem> items;
    assert(CaptureInventory(memory,0x10000,items));assert(items.size()==1);
    assert(items[0].record=="items/a.dbr"&&items[0].stack==3&&items[0].bag==1&&items[0].x==16&&items[0].y==32);
    assert(CaptureOwnedInventory(memory,0x10000+0xd88,items)&&items.size()==1&&items[0].record=="items/a.dbr");
    assert(CaptureOwnedCharacterInventory(memory,0x10000,items)&&items.size()==1);
    assert(memory.bytes==before); // Entire fixture is unchanged by traversal.
    Fixture(memory);memory.Put(0x10000+0x5d0,std::uintptr_t(0x22000));
    memory.Put(0x10000+0x5d8,std::uintptr_t(0x22001));memory.Put(0x10000+0x5e0,std::uintptr_t(0x22001));
    assert(CaptureOwnedCharacterInventory(memory,0x10000,items)&&items.size()==1);
    memory.Put(0x10000+0xd90,std::uintptr_t(0x20000+1028));assert(!CaptureInventory(memory,0x10000,items)&&items.empty());
    Fixture(memory);memory.Put(0x60000,std::uintptr_t(0x60000));assert(!CaptureInventory(memory,0x10000,items));
    Fixture(memory);memory.Put(0x10000+0x4828,std::uintptr_t(0x30000+72));assert(!CaptureInventory(memory,0x10000,items));
    Fixture(memory);memory.objects[42]=0;assert(!CaptureInventory(memory,0x10000,items));
    Fixture(memory);memory.Put(0x70000+0x550,std::uint64_t(257));assert(!CaptureInventory(memory,0x10000,items));
    Fixture(memory);memory.Put(0x70000+0x6b0,0u);assert(!CaptureInventory(memory,0x10000,items));
    assert(!CaptureInventory(memory,0,items));
    Fixture(memory);memory.Put(0x10000+0x4828,std::uintptr_t(0x30000+64));memory.Put(0x10000+0x4830,std::uintptr_t(0x30000+72));
    std::uintptr_t begin=0;unsigned count=0;assert(InventoryVector(memory,0x10000+0x4820,8,8,begin,count)&&count==8);
    Fixture(memory);assert(CaptureInventoryViews(memory,0x10000+0xd88,{0x40000+0x20},items));
    assert(items.size()==1&&items[0].internalId==42&&items[0].bag==0);
    memory.Put(0x10000+0xd90,std::uintptr_t(0x20000+8));memory.Put(0x10000+0xd98,std::uintptr_t(0x20000+8));memory.Put(0x20004,84u);
    assert(CaptureInventoryViews(memory,0x10000+0xd88,{0x40000+0x20},items)&&items.size()==1);
    assert(!CaptureInventoryViews(memory,0x10000+0xd88,{},items));
    Fixture(memory);memory.Put(0x10000+0xda0,std::uintptr_t(0x41000));
    memory.Put(0x41000+0x20,std::uintptr_t(0x50000));memory.Put(0x41000+0x28,std::uint64_t(1));
    memory.Put(0x40000+0x20,std::uintptr_t(0x61000));memory.Put(0x40000+0x28,std::uint64_t(0));
    memory.Put(0x61000+0x19,static_cast<unsigned char>(1));memory.Put(0x61000+8,std::uintptr_t(0x61000));
    assert(CaptureInventory(memory,0x10000,items)&&items.size()==1&&items[0].bag==0);
    struct Reader : InventoryReader { bool Read(std::vector<InventoryDescriptor>& value) override {
        InventoryDescriptor item;item.itemId="33333333-3333-3333-3333-333333333333";
        item.record="items/a.dbr";item.stack=3;value={item};return true;
    }} reader;
    const std::string session="11111111-1111-1111-1111-111111111111";
    Core core(session,true,nullptr,{},&reader);
    Request request;request.requestId="22222222-2222-2222-2222-222222222222";
    request.createdAtMs=100;request.sessionId=session;request.verb=Verb::Negotiate;
    assert(core.Dispatch(request,100).error==Error::None);
    request.requestId="44444444-4444-4444-4444-444444444444";request.verb=Verb::Snapshot;request.domain=Domain::Inventory;
    auto snapshot=core.Dispatch(request,100);assert(snapshot.error==Error::None&&snapshot.snapshot.inventory.size()==1);
    assert(snapshot.snapshot.domain==Domain::Inventory&&snapshot.snapshot.inventory[0].record=="items/a.dbr");
    for(unsigned i=0;i<70;++i) {
        request.requestId="55555555-5555-5555-5555-"+std::string(11,'0')+char('1'+i%9);
        request.createdAtMs=3000+i*3000;
        assert(core.Dispatch(request,request.createdAtMs).error==Error::None);
    }
    request.requestId="66666666-6666-6666-6666-666666666666";request.verb=Verb::Subscribe;
    assert(core.Dispatch(request,request.createdAtMs).error==Error::None);
    struct FullReader:InventoryReader {bool Read(std::vector<InventoryDescriptor>& out) override {
        out.clear();for(unsigned i=0;i<256;++i){InventoryDescriptor value;value.record=std::string(256,'"');
            value.prefix=value.suffix=value.component=value.augment=value.record;value.stack=1;out.push_back(value);}return true;
    }} fullReader;
    Core full(session,true,nullptr,{},&fullReader);
    request.requestId="99999999-9999-9999-9999-999999999999";request.verb=Verb::Negotiate;
    assert(full.Dispatch(request,request.createdAtMs).error==Error::None);
    request.requestId="aaaaaaaa-aaaa-aaaa-aaaa-aaaaaaaaaaaa";request.verb=Verb::Snapshot;request.domain=Domain::Inventory;
    auto first=full.Dispatch(request,request.createdAtMs);assert(first.pageCount==16&&first.pageIndex==0&&first.snapshot.inventory.size()==16);
    assert(EncodeWire(request,first,session,"",{},"eeeeeeee-eeee-eeee-eeee-eeeeeeeeeeee","").size()<65536);
    request.snapshotId=first.snapshot.snapshotId;request.pageIndex=1;request.requestId="bbbbbbbb-bbbb-bbbb-bbbb-bbbbbbbbbbbb";
    auto second=full.Dispatch(request,request.createdAtMs);assert(second.error==Error::None&&second.pageIndex==1&&second.snapshot.snapshotId==first.snapshot.snapshotId);
    request.requestId="cccccccc-cccc-cccc-cccc-cccccccccccc";
    assert(full.Dispatch(request,request.createdAtMs).error==Error::ResyncRequired);
    Core paged(session,true,nullptr,{},&fullReader);request.snapshotId.clear();request.pageIndex=0;
    request.verb=Verb::Negotiate;request.requestId="eeeeeeee-eeee-eeee-eeee-eeeeeeeeeeee";
    assert(paged.Dispatch(request,request.createdAtMs).error==Error::None);
    unsigned received=0;
    for(unsigned page=0;page<16;++page){
        char id[37];std::snprintf(id,sizeof id,"eeeeeeee-eeee-eeee-eeee-%012x",page+1);request.requestId=id;
        request.verb=Verb::Snapshot;request.pageIndex=page;
        auto part=paged.Dispatch(request,request.createdAtMs);assert(part.error==Error::None&&part.pageIndex==page&&part.pageCount==16);
        received+=static_cast<unsigned>(part.snapshot.inventory.size());
        assert(EncodeWire(request,part,session,"",{},"ffffffff-ffff-ffff-ffff-ffffffffffff","").size()<=65536);
        request.snapshotId=part.snapshot.snapshotId;
    }
    assert(received==256);
    request.pageIndex=2;request.requestId="dddddddd-dddd-dddd-dddd-dddddddddddd";full.InvalidateWorld();
    assert(full.Dispatch(request,request.createdAtMs).error==Error::ResyncRequired);
    request.requestId="77777777-7777-7777-7777-777777777777";request.verb=Verb::Negotiate;
    assert(core.Dispatch(request,request.createdAtMs).error==Error::None);
    request.requestId="88888888-8888-8888-8888-888888888888";request.verb=Verb::Subscribe;
    assert(core.Dispatch(request,request.createdAtMs).error==Error::None);
    std::cout<<"native inventory reader: all assertions passed\n";
}
