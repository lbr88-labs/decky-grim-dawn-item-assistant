#pragma once
// Internal exact-build layout reader. This interface is never exposed over IPC.
#include <cstdint>
#include <cstring>
#include <cmath>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace gdia { namespace live {
struct InventoryItem {
    std::uint32_t internalId=0, stack=0;
    std::uintptr_t internalObject=0;
    unsigned bag=0,x=0,y=0;
    std::string record,prefix,suffix,component,augment;
    std::string fingerprintMaterial;
};
class InventoryMemory {
public:
    virtual ~InventoryMemory()=default;
    virtual bool Read(std::uintptr_t address,void* out,std::size_t size)=0;
    virtual std::uintptr_t Resolve(unsigned id)=0;
};
template<class T> inline bool InventoryRead(InventoryMemory& memory,std::uintptr_t at,T& value) {
    return at>=0x10000 && at<=UINTPTR_MAX-sizeof(T) && memory.Read(at,&value,sizeof value);
}
inline bool InventoryVector(InventoryMemory& memory,std::uintptr_t at,unsigned stride,unsigned maximum,
                            std::uintptr_t& begin,unsigned& count) {
    std::uintptr_t end=0,capacity=0;
    if(!InventoryRead(memory,at,begin)||!InventoryRead(memory,at+8,end)||!InventoryRead(memory,at+16,capacity))return false;
    if(!begin&&!end&&!capacity){count=0;return true;}
    if(begin<0x10000||end<begin||capacity<end||begin%stride||
       (end-begin)%stride||(capacity-begin)%stride||(capacity-begin)/stride>maximum*4)return false;
    count=static_cast<unsigned>((end-begin)/stride);return count<=maximum;
}
inline bool InventoryString(InventoryMemory& memory,std::uintptr_t at,std::string& out) {
    std::uint64_t length=0,capacity=0;std::uintptr_t text=at;
    if(!InventoryRead(memory,at+16,length)||!InventoryRead(memory,at+24,capacity)||length>256||capacity<length)return false;
    if(capacity>=16&&!InventoryRead(memory,at,text))return false;
    if(capacity<16&&length>15)return false;
    char buffer[257]={};
    if(text<0x10000||!memory.Read(text,buffer,static_cast<std::size_t>(length)+1)||buffer[length])return false;
    // Record paths are ASCII. Reject controls/non-ASCII instead of lossy replacement.
    for(std::size_t i=0;i<length;++i)if(buffer[i]<32||static_cast<unsigned char>(buffer[i])>126)return false;
    out.assign(buffer,static_cast<std::size_t>(length));return true;
}
inline bool ResolveInventoryItems(InventoryMemory& memory,std::map<unsigned,InventoryItem>& found,
                                  std::vector<InventoryItem>& output) {
    std::vector<InventoryItem> result;
    for(auto& pair:found) {
        auto item=pair.second;item.internalObject=memory.Resolve(item.internalId);
        if(item.internalObject<0x10000||item.internalObject>UINTPTR_MAX-0x6c8)return false;
        const auto replica=item.internalObject+0x538;unsigned id=0;
        if(!InventoryRead(memory,replica,id)||id!=item.internalId||
           !InventoryRead(memory,replica+0x178,item.stack)||!item.stack||item.stack>1000000||
           !InventoryString(memory,replica+8,item.record)||item.record.empty()||
           !InventoryString(memory,replica+0x28,item.prefix)||!InventoryString(memory,replica+0x48,item.suffix)||
           !InventoryString(memory,replica+0x90,item.component)||!InventoryString(memory,replica+0xd8,item.augment))return false;
        for(unsigned offset:{8u,0x28u,0x48u,0x70u,0x90u,0xb0u,0xd8u,0x100u,0x120u,0x140u}) {
            std::string text;if(!InventoryString(memory,replica+offset,text))return false;
            item.fingerprintMaterial+=std::to_string(text.size())+":"+text+";";
        }
        for(unsigned offset:{0x68u,0xd0u,0xf8u,0xfcu,0x160u,0x17cu,0x180u,0x184u,0x188u}) {
            unsigned value=0;if(!InventoryRead(memory,replica+offset,value))return false;
            item.fingerprintMaterial+=std::to_string(value)+";";
        }
        result.push_back(item);
    }
    output.swap(result);return true;
}
inline bool CaptureOwnedInventory(InventoryMemory& memory,std::uintptr_t itemIds,std::vector<InventoryItem>& output) {
    output.clear();std::uintptr_t ids=0;unsigned count=0;
    if(!InventoryVector(memory,itemIds,4,256,ids,count))return false;
    std::map<unsigned,InventoryItem> found;
    for(unsigned i=0;i<count;++i){unsigned id=0;if(!InventoryRead(memory,ids+i*4,id)||!id||found.count(id))return false;
        InventoryItem item;item.internalId=id;found[id]=item;}
    return ResolveInventoryItems(memory,found,output);
}
inline bool CaptureOwnedCharacterInventory(InventoryMemory& memory,std::uintptr_t player,std::vector<InventoryItem>& output) {
    output.clear();if(player<0x10000||player>UINTPTR_MAX-0xda0)return false;
    std::map<unsigned,InventoryItem> found;
    const auto capture=[&](std::uintptr_t at,unsigned stride,bool required) {
        std::uintptr_t begin=0;unsigned count=0;if(!InventoryVector(memory,at,stride,256,begin,count))return !required;
        for(unsigned i=0;i<count;++i){unsigned id=0;if(!InventoryRead(memory,begin+i*stride,id)||!id)return false;
            if(found.count(id))continue;
            InventoryItem item;item.internalId=id;found[id]=item;}
        return true;
    };
    if(!capture(player+0xd88,4,true)||!capture(player+0x5d0,12,false))return false;
    return ResolveInventoryItems(memory,found,output);
}
inline bool CaptureInventoryViews(InventoryMemory& memory,std::uintptr_t itemIds,
                                  const std::vector<std::uintptr_t>& inventoryMaps,
                                  std::vector<InventoryItem>& output) {
    output.clear();std::uintptr_t ids=0;unsigned count=0;
    if(!InventoryVector(memory,itemIds,4,256,ids,count)||inventoryMaps.empty()||inventoryMaps.size()>9)return false;
    std::set<unsigned> inventoryIds;
    for(unsigned i=0;i<count;++i){unsigned id=0;if(!InventoryRead(memory,ids+i*4,id)||!id||!inventoryIds.insert(id).second)return false;}
    std::map<unsigned,InventoryItem> found;
    for(unsigned bag=0;bag<inventoryMaps.size();++bag) {
        std::uintptr_t head=0,root=0;std::uint64_t size=0;unsigned char nil=0;
        const auto map=inventoryMaps[bag];
        if(!map||!InventoryRead(memory,map,head)||
           !InventoryRead(memory,map+8,size)||size>256||!InventoryRead(memory,head+0x19,nil)||nil!=1||
           !InventoryRead(memory,head+8,root))return false;
        std::vector<std::uintptr_t> pending{root};std::set<std::uintptr_t> seen;
        while(!pending.empty()) {
            const auto node=pending.back();pending.pop_back();if(node==head)continue;
            if(seen.size()>=256||!seen.insert(node).second)return false;
            std::uintptr_t left=0,right=0;unsigned id=0;float rect[4]={};
            if(!InventoryRead(memory,node+0x19,nil)||nil!=0||!InventoryRead(memory,node,left)||
               !InventoryRead(memory,node+16,right)||!InventoryRead(memory,node+0x1c,id)||
               !memory.Read(node+0x20,rect,sizeof rect)||!inventoryIds.count(id)||found.count(id))return false;
            for(float value:rect)if(!std::isfinite(value)||value<0||value>1024||std::floor(value)!=value)return false;
            if(rect[2]<=0||rect[3]<=0)return false;
            InventoryItem item;item.internalId=id;item.bag=bag;item.x=static_cast<unsigned>(rect[0]);item.y=static_cast<unsigned>(rect[1]);
            found[id]=item;pending.push_back(left);pending.push_back(right);
        }
        if(seen.size()!=size)return false;
    }
    // Character::GetInventoryItems includes equipment and other owned items;
    // each sack map is only the bag subset. Membership above proves every
    // captured sack id is character-owned, but equality would reject any
    // equipped character.
    return ResolveInventoryItems(memory,found,output);
}
inline bool CaptureInventory(InventoryMemory& memory,std::uintptr_t player,std::vector<InventoryItem>& output) {
    output.clear();if(player<0x10000||player>UINTPTR_MAX-0x4838)return false;
    std::uintptr_t bags=0;unsigned bagCount=0;
    if(!InventoryVector(memory,player+0x4820,8,8,bags,bagCount))return false;
    // Character::GetInventory returns the CharacterInventory wrapper at
    // player+0xd80. Its +0x20 field points at the primary InventorySack;
    // InventorySack::GetInventory returns that sack's map at +0x20.
    std::uintptr_t primarySack=0;
    if(!InventoryRead(memory,player+0xda0,primarySack)||!primarySack)return false;
    std::vector<std::uintptr_t> maps{primarySack+0x20};
    for(unsigned bag=0;bag<bagCount;++bag){std::uintptr_t sack=0;
        if(!InventoryRead(memory,bags+bag*8,sack)||!sack)return false;
        maps.push_back(sack+0x20);}
    return CaptureInventoryViews(memory,player+0xd88,maps,output);
}
} }
