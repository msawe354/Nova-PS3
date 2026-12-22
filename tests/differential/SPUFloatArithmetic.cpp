#include "spu/SPU.hpp"
#include <array>
#include <iostream>
namespace {
using U=uint32_t;using Q=nova::Spu::Quad;
constexpr U add=0x2c4,sub=0x2c5,mul=0x2c6;
void run(nova::Spu& s,U op){s.pc=0;for(U i=0;i<4;i++)s.ls[i]=uint8_t(op>>(24-8*i));s.step();}
U inst(U code,U rt,U ra,U rb){return (code<<21)|(rb<<14)|(ra<<7)|rt;}
// Independent fixed binary column arithmetic: column 300 represents 1.
// Each operand contributes its actual set bits, not a host float or
// production-style shifted significand. 560 columns also hold exact products.
U oracle(U code,U a,U b,U& flags){
    std::array<int,560> bits{};
    U ea=(a>>23)&255,eb=(b>>23)&255,fa=a&0x7fffff,fb=b&0x7fffff;
    if(ea==255 || eb==255 || (!ea && fa) || (!eb && fb)) flags|=1;
    bool sa=a>>31,sb=(b>>31)^(code==sub),negative;
    U ma=ea?(a&0x7fffffff):0,mb=eb?(b&0x7fffffff):0;
    if(code==mul){
        negative=sa!=sb;
        if(!ma || !mb)return 0;
        for(U i=0;i<24;i++)if(((fa|0x800000)>>i)&1)
            for(U j=0;j<24;j++)if(((fb|0x800000)>>j)&1)++bits[ea+eb+i+j];
    } else {
        negative=ma>=mb?sa:sb;
        if(ma)for(U i=0;i<24;i++)if(((fa|0x800000)>>i)&1)bits[150+ea+i]+=sa==negative?1:-1;
        if(mb)for(U i=0;i<24;i++)if(((fb|0x800000)>>i)&1)bits[150+eb+i]+=sb==negative?1:-1;
    }
    for(U i=0;i+1<bits.size();i++) {
        int carry=bits[i]>=0?bits[i]/2:-((1-bits[i])/2);
        bits[i]-=2*carry;bits[i+1]+=carry;
    }
    int high=int(bits.size())-1;while(high>=0 && !bits[high])--high;
    if(high<0)return 0;
    if(high<174){flags|=3;return 0;}
    U sign=negative?0x80000000:0,mantissa=0;
    for(int i=0;i<24;i++)mantissa=2*mantissa+bits[high-i];
    if(high>428 || (high==428 && mantissa==0xffffff &&
       std::any_of(bits.begin(),bits.begin()+high-23,[](int b){return b!=0;}))) {
        flags|=5;return sign|0x7fffffff;
    }
    if(high==428)flags|=1;
    return sign|(U(high-173)<<23)|(mantissa&0x7fffff);
}
}
int main() try {
    nova::Spu s;U count=0,random=0x39f4745a;auto next=[&]{random^=random<<13;random^=random>>17;random^=random<<5;return random;};
    constexpr U edge[]={0,0x80000000,1,0x807fffff,0x00800000,0x00800001,0x00ffffff,0x01000000,
        0x80800000,0x80800001,0x3f7fffff,0x3f800000,0xbf800000,0x3f800001,0x40000000,
        0x7effffff,0x7f000000,0x7f7fffff,0x7f800000,0x7f800001,0x7ffffffe,0x7fffffff,
        0xff7fffff,0xff800000,0xfffffffe,0xffffffff};
    for(U code:{add,sub,mul}) {
        constexpr U n=std::size(edge);Q flag{};
        for(U j=0;j<3100;j++) {
            Q a,b,expected;
            for(U i=0;i<4;i++) {
                U idx=j*4+i;
                if(idx<n*n){a[i]=edge[idx/n];b[i]=edge[idx%n];}
                else if(idx<n*n+768){ // concentrate near cancellation and normalization boundaries
                    a[i]=next();U delta=idx%5;b[i]=((a[i]&0x7fffffff)+delta)^((idx&1)<<31);
                } else {a[i]=next();b[i]=next();}
                if(!(j%7))flag[i]=0;
                expected[i]=oracle(code,a[i],b[i],flag[i]);
            }
            if(!(j%7)){s.reg[6]={};run(s,inst(0x3ba,0,6,0));}
            s.reg[1]=a;s.reg[2]=b;U rt=1+j%3;run(s,inst(code,rt,1,2));run(s,inst(0x398,4,0,0));
            if(s.reg[rt]!=expected || s.reg[4]!=flag) {
                for(U k=0;k<4;k++)if(s.reg[rt][k]!=expected[k] || s.reg[4][k]!=flag[k])
                    std::cerr<<std::hex<<"op "<<code<<" a "<<a[k]<<" b "<<b[k]<<" expected "<<expected[k]<<"/"<<flag[k]<<" actual "<<s.reg[rt][k]<<"/"<<s.reg[4][k]<<'\n';
                return 2;
            }
            count+=4;
        }
    }
    // (3 + 4) * 8 - 14 = 42, consumed by the guest's existing CFLTS and mailbox.
    s.reg[1].fill(0x40400000);s.reg[2].fill(0x40800000);s.reg[5].fill(0x41000000);s.reg[6].fill(0x41600000);
    run(s,inst(add,3,1,2));run(s,inst(mul,3,3,5));run(s,inst(sub,3,3,6));
    run(s,(0x1d8u<<22)|(173u<<14)|(3u<<7)|4);run(s,(0x10du<<21)|(28u<<7)|4);
    if(s.outbox!=42)return 3;
    std::cout<<count<<" FA/FS/FM lanes and sticky flags matched independent 560-bit columns; mailbox=42\n";
} catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
