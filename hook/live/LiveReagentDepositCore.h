#pragma once
#include <cstddef>
#include <cstdint>

namespace gdia { namespace live {

class ReagentDepositMemory {
public:
    virtual ~ReagentDepositMemory() = default;
    virtual bool Read(std::uintptr_t address,void* out,std::size_t size)=0;
};

template<class T>
bool ReadReagentDeposit(ReagentDepositMemory& memory,std::uintptr_t address,T& value) {
    return memory.Read(address,&value,sizeof value);
}

inline bool ResolveReagentDepositController(ReagentDepositMemory& memory,std::uintptr_t player,
                                             std::uintptr_t& controller) {
    controller=0;
    if(player<0x10000||player>UINTPTR_MAX-0x4800)return false;
    const std::uintptr_t candidate=player+0x4800;
    std::uintptr_t owner=0,begin=0,end=0,capacity=0;
    if(!ReadReagentDeposit(memory,candidate+0x10,owner)||owner<0x10000||
       !ReadReagentDeposit(memory,candidate+0x20,begin)||
       !ReadReagentDeposit(memory,candidate+0x28,end)||
       !ReadReagentDeposit(memory,candidate+0x30,capacity))return false;
    if(begin<0x10000||begin%alignof(std::uintptr_t)||end<begin||capacity<end||
       (end-begin)%sizeof(std::uintptr_t)||(capacity-begin)%sizeof(std::uintptr_t)||
       (end-begin)/sizeof(std::uintptr_t)>8||(capacity-begin)/sizeof(std::uintptr_t)>8)return false;
    for(std::uintptr_t at=begin;at<end;at+=sizeof(std::uintptr_t)){
        std::uintptr_t sack=0;
        if(!ReadReagentDeposit(memory,at,sack)||sack<0x10000)return false;
    }
    controller=candidate;
    return true;
}

} }
