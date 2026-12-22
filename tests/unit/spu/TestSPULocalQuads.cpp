#include "spu/SPU.hpp"
#include <iostream>
using W=uint32_t;
using Quad=nova::Spu::Quad;
static void encode(nova::Spu& s,W pos,W op) {
    for(unsigned j=0;j<4;++j) s.ls[pos+j]=uint8_t(op>>(24-8*j));
}
int main() {
    nova::Spu s;
    constexpr W pc=0x2bbb0;
    constexpr Quad input{0xab17f439,0x8cd360e2,0x071f205d,0x035a20f3};
    constexpr Quad out{0xcd97821f,0x198d075e,0xa3ec9fb2,0x37b043c0};
    unsigned checks=0;
    for(W target:{0u,0x170u,0x12340u,0x3fff0u}) for(unsigned form=0;form<4;++form) {
        W before=(target-1)&0x3ffffu,after=(target+16)&0x3ffffu;
        s.ls[before]=0x91; s.ls[after]=0xa7;
        for(unsigned j=0;j<4;++j) encode(s,target+4*j,input[j]);
        for(bool write:{false,true}) {
            s.pc=pc;
            W ins=0;
            if(form==0) { // D, signed displacement -16; clear EA low nibble
                s.reg[1][0]=target+16+9;
                ins=((write?0x24u:0x34u)<<24)|(1023u<<14)|(1<<7)|3;
            } else if(form==1) { // X, address wraps through 256 KiB
                s.reg[1][0]=0x3fff0; s.reg[2][0]=target+16+15;
                ins=((write?0x144u:0x1c4u)<<21)|(2<<14)|(1<<7)|3;
            } else { // absolute and PC-relative, ignore intra-quadword offset
                unsigned imm=((target+12-(form==3?pc:0))/4)&65535;
                auto op=form==2?(write?0x104u:0x184u):(write?0x11cu:0x19cu);
                ins=(op<<21)|(imm<<7)|3;
            }
            if(write) s.reg[3]=out;
            encode(s,pc,ins); s.step();
            if(!write && s.reg[3]!=input) return 1;
            if(write) for(unsigned j=0;j<16;++j) {
                if(s.ls[target+j]!=uint8_t(out[j/4]>>(24-8*(j%4)))) return 2;
            }
            if(s.pc!=pc+4 || s.ls[before]!=0x91 || s.ls[after]!=0xa7) return 3;
            ++checks;
        }
        // Existing byte-addressed word reader must retain big-endian order.
        if(s.word(target+1)!=0x97821f19 || s.word(target+12)!=out[3]) return 4;
    }
    // Guest code produced by STQA must be visible at the next fetch.
    s.pc=pc; s.reg[3]={42,0,0,0};encode(s,pc,(0x104u<<21)|(0x40u<<7)|3);
    s.step();s.pc=0x100;s.step();
    if(!s.stopped || s.stop_code!=42) return 5;
    std::cout<<checks<<" local-store guest load/store cases and instruction visibility passed\n";
}
