#include "hle/HLEModule.hpp"
#include <algorithm>
#include <iostream>
namespace {
using U=uint32_t;
void check(bool v,const char* why){if(!v) throw std::runtime_error(why);}
}
int main() try {
    constexpr U unit=65536,base=0x30000000,addr=base+unit-3,guard=0x91;
    nova::Ppu p(4*unit);
    // Deliberately noncontiguous physical backing for consecutive virtual pages.
    p.vm.mappings={{base,1},{base+unit,2}};
    p.vm.objects.emplace(1,nova::VirtualAddressSpace::Object{2*unit,unit,unit,base,false});
    p.vm.objects.emplace(2,nova::VirtualAddressSpace::Object{0,unit,unit,base+unit,false});
    auto call=nova::resolve_hle("cellSysutil",0x938013a0);check(call,"profile import missing");
    auto get=[&](U id,uint64_t ptr,U size){p.gpr[3]=id;p.gpr[4]=ptr;p.gpr[5]=size;call(p);return p.gpr[3];};
    std::fill(p.memory.begin(),p.memory.end(),guard);
    auto left=p.reservations.reserve(3*unit-3,p.memory),right=p.reservations.reserve(0,p.memory);
    p.vm.objects.at(2).read_only=true;
    check(get(0x113,addr,128) && left->valid && right->valid,"partial read-only output touched a reservation");
    check(get(0x113,0,128) && get(0x113,0xfffffff0,128) && get(0x111,addr,128) &&
          get(0x131,addr,0) && get(0x131,addr,63) && get(0x131,addr,65),
          "unsupported input accepted");
    check(std::ranges::all_of(p.memory,[](uint8_t b){return b==guard;}),"failure partially changed guest bytes");
    p.vm.objects.at(2).read_only=false;
    check(!get(0x113,addr,128) && !left->valid && !right->valid,"valid mapped output not written");
    check(std::string_view(reinterpret_cast<char*>(p.memory.data()+3*unit-3),3)=="NOV" &&
          p.memory[0]=='A' && p.memory[1]==0 &&
          std::all_of(p.memory.begin()+2,p.memory.begin()+125,[](auto b){return b==0;}) &&
          p.memory[3*unit-4]==guard && p.memory[125]==guard, "wrong mapped bytes, terminator, padding, or guard");
    check(!get(0x131,0x101,64) &&
          std::string_view(reinterpret_cast<char*>(p.memory.data()+0x101),9)==std::string_view("Player 1\0",9),
          "virtual username is not deterministic");
    std::cout<<"sysutil virtual profile strict sizes, mapped output, reservations and guards passed\n";
} catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
