#include "spu/SPU.hpp"
#include <array>
#include <iostream>
namespace {
using U=uint32_t;using Q=nova::Spu::Quad;
void run(nova::Spu& s,U op){s.pc=0;for(U i=0;i<4;i++)s.ls[i]=uint8_t(op>>(24-8*i));s.step();}
U fused(U op,U rt,U a,U b,U c){return (op<<28)|(rt<<21)|(b<<14)|(a<<7)|c;}
// Exact signed bit-columns. Propagate through a wide two's-complement
// accumulator, then take the magnitude and extract 24 bits toward zero.
U reference(U op,U a,U b,U c,U& flags) {
    std::array<int,560> columns{};
    auto exponent=[](U v){return (v>>23)&255;};
    auto fraction=[](U v){return 0x800000u|(v&0x7fffffu);};
    for(U x:{a,b,c})if(exponent(x)==255 || (!exponent(x) && (x&0x7fffff)))flags|=1;
    auto ea=exponent(a),eb=exponent(b),ec=exponent(c);
    int ps=(((a^b)>>31)^(op==13))?-1:1,cs=((c>>31)^(op==15))?-1:1;
    if(ea && eb) for(U i=0;i<24;++i)if(fraction(a)&(1u<<i))
        for(U j=0;j<24;++j)if(fraction(b)&(1u<<j))columns[ea+eb+i+j]+=ps;
    if(ec)for(U i=0;i<24;++i)if(fraction(c)&(1u<<i))columns[150+ec+i]+=cs;
    int carry=0;
    for(int& bit:columns){int v=bit+carry;carry=v>=0?v/2:-((1-v)/2);bit=v-2*carry;}
    if(carry!=0 && carry!=-1)throw std::runtime_error("reference exceeded 560 bits");
    const U sign=carry?0x80000000u:0;
    if(sign){carry=1;for(int& bit:columns){int v=(1-bit)+carry;bit=v%2;carry=v/2;}}
    int h=int(columns.size())-1;while(h>=0 && !columns[h])--h;
    if(h<0)return 0;
    if(h<174){flags|=3;return 0;}
    U mant=0;for(int i=0;i<24;++i)mant=2*mant+columns[h-i];
    if(h>428 || (h==428 && mant==0xffffff && std::any_of(columns.begin(),columns.begin()+h-23,
            [](int bit){return bit!=0;}))){flags|=5;return sign|0x7fffffff;}
    if(h==428)flags|=1;
    return sign|(U(h-173)<<23)|(mant&0x7fffff);
}
}
int main() try {
    nova::Spu s;U count=0,random=0x4123b93a;auto next=[&]{random^=random<<13;random^=random>>17;random^=random<<5;return random;};
    // These results distinguish fusion from an already truncated, saturated,
    // or flushed FM result used as a subsequent addend.
    s.reg[1]={0x3f800001,0x7fffffff,0x00800000,0x00800000};
    s.reg[2]={0x3f7ffffe,0x40000000,0x00800000,0x00800000};
    s.reg[3]={0xbf800000,0xffffffff,0xbf800000,0};
    run(s,fused(14,4,1,2,3));run(s,(0x398u<<21)|5);
    if(s.reg[4]!=Q{0xa8800000,0x7fffffff,0xbf7fffff,0} || s.reg[5]!=Q{0,1,0,3})return 1;
    constexpr U edge[]={0,1,0x00800000,0x80800000,0x00800001,0x3f800000,0xbf800000,0x3f800001,
        0x3f7fffff,0x40000000,0x7f800000,0x7fffffff,0xff800001,0xffffffff};
    for(U op:{13u,14u,15u}){
        constexpr U n=std::size(edge);Q flags{};
        for(U j=0;j<3100;++j){
            Q a,b,c,expected;
            for(U i=0;i<4;i++){
                const U k=j*4+i;
                if(k<n*n*n){a[i]=edge[k%n];b[i]=edge[(k/n)%n];c[i]=edge[k/(n*n)];}
                else if(k<n*n*n+1000){a[i]=0x3f800000+(next()&0xfffff);
                    b[i]=0x3f800000-(next()&0x7ffff);c[i]=(op==14?0xbf800000u:0x3f800000u)+(next()&0x7ffff);}
                else {a[i]=next();b[i]=next();c[i]=next();}
                if(!(j%5))flags[i]=0;
                expected[i]=reference(op,a[i],b[i],c[i],flags[i]);
            }
            if(!(j%5)){s.reg[6]={};run(s,(0x3bau<<21)|(6u<<7));}
            s.reg[1]=a;s.reg[2]=b;s.reg[3]=c;U rt=(j&3)+1;run(s,fused(op,rt,1,2,3));run(s,(0x398u<<21)|5);
            if(s.reg[rt]!=expected || flags!=s.reg[5]){
                for(U i=0;i<4;++i)if(s.reg[rt][i]!=expected[i] || flags[i]!=s.reg[5][i])std::cerr<<std::hex<<op<<' '<<a[i]<<' '<<b[i]<<' '<<c[i]<<" want "<<expected[i]<<'/'<<flags[i]<<" got "<<s.reg[rt][i]<<'/'<<s.reg[5][i]<<'\n';
                return 2;
            }
            count+=4;
        }
    }
    std::cout<<count<<" fused FMA/FMS/FNMS lane results and flags matched exact signed columns\n";
} catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
