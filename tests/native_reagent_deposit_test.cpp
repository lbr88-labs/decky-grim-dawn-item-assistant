#include "LiveReagentDepositCore.h"
#include <cassert>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <map>

using namespace gdia::live;

struct Memory final : ReagentDepositMemory {
    std::map<std::uintptr_t, unsigned char> bytes;
    template<class T> void Put(std::uintptr_t at,const T& value) {
        const auto* source=reinterpret_cast<const unsigned char*>(&value);
        for(std::size_t index=0;index<sizeof value;++index)bytes[at+index]=source[index];
    }
    bool Read(std::uintptr_t at,void* out,std::size_t size) override {
        auto* target=static_cast<unsigned char*>(out);
        for(std::size_t index=0;index<size;++index){auto found=bytes.find(at+index);if(found==bytes.end())return false;target[index]=found->second;}
        return true;
    }
};

static void ValidFixture(Memory& memory) {
    const std::uintptr_t controller=0x14800,owner=0x22000,begin=0x30000,sack=0x40000;
    memory.Put(controller+0x10,owner);
    memory.Put(controller+0x20,begin);
    memory.Put(controller+0x28,begin+sizeof(std::uintptr_t));
    memory.Put(controller+0x30,begin+sizeof(std::uintptr_t));
    memory.Put(begin,sack);
}

static void Rejects(Memory& memory) {
    std::uintptr_t controller=0xdeadbeef;
    assert(!ResolveReagentDepositController(memory,0x10000,controller));
    assert(controller==0);
}

int main() {
    Memory memory;ValidFixture(memory);std::uintptr_t controller=0;
    assert(ResolveReagentDepositController(memory,0x10000,controller));
    assert(controller==0x14800);

    controller=0xdeadbeef;assert(!ResolveReagentDepositController(memory,0,controller));assert(controller==0);

    ValidFixture(memory);memory.Put(std::uintptr_t(0x14810),std::uintptr_t(0));Rejects(memory);
    ValidFixture(memory);memory.Put(std::uintptr_t(0x14828),std::uintptr_t(0x2ffff));Rejects(memory);
    ValidFixture(memory);memory.Put(std::uintptr_t(0x14828),std::uintptr_t(0x30048));memory.Put(std::uintptr_t(0x14830),std::uintptr_t(0x30048));Rejects(memory);
    ValidFixture(memory);memory.Put(std::uintptr_t(0x14820),std::uintptr_t(0x30001));memory.Put(std::uintptr_t(0x14828),std::uintptr_t(0x30009));
    memory.Put(std::uintptr_t(0x14830),std::uintptr_t(0x30009));memory.Put(std::uintptr_t(0x30001),std::uintptr_t(0x40000));Rejects(memory);
    ValidFixture(memory);memory.Put(std::uintptr_t(0x30000),std::uintptr_t(0));Rejects(memory);

    std::cout << "native reagent deposit: all assertions passed\n";
}
