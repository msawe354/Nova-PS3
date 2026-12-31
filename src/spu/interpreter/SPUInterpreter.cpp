#include "spu/SPU.hpp"
#include "ExtendedSingle.hpp"
#include "ExtendedArithmetic.hpp"
#include "ShuffleBytes.hpp"
#include <atomic>
#include <cmath>
#include <algorithm>


namespace nova {
namespace {
using Quad=Spu::Quad;
using U32=Spu::U32;
// SPU ISA 9, FI: the low ten bits encode slope, not mantissa.
// Fit a line over each interval of the four high fraction bits.
U32 estimate(U32 raw,bool root) {
    unsigned e=(raw>>23)&255;
    if(!e) return 0x7ffffc00;
    unsigned sign=root?0:raw&0x80000000u;
    double x=1.+double((raw>>19)&15)/16;
    int power=int(e)-127;
    auto value=[&](double m) {
        double n=std::ldexp(m,power);
        return root?1./std::sqrt(n):1./n;
    };
    double start=value(x),end=value(x+1./16),mid=value(x+1./32);
    int exponent=std::ilogb(mid);
    if(exponent < -126) return 0;
    double scale=std::ldexp(8192.,-exponent);
    long base=std::clamp(std::lround((start-((start+end)/2-mid)/2)*scale),8192L,16383L);
    long slope=std::clamp(std::lround((start-end)*scale),0L,1023L);
    return sign|(U32(exponent+127)<<23)|(U32(base-8192)<<10)|U32(slope);
}
U32 interpolate(U32 x,U32 coeff) {
    int e=(coeff>>23)&255;
    if(!e) return 0;
    int64_t sig=int64_t(0x800000|(coeff&0x7ffc00))<<9;
    sig-=int64_t(coeff&1023)*(x&0x7ffff);
    if(sig<(1LL<<32)) {sig*=2;--e;}
    return !e?0:(coeff&0x80000000u)|(U32(e)<<23)|(U32(sig>>9)&0x7fffff);
}
double pair_value(const Quad& q,unsigned i) {
    return std::bit_cast<double>((uint64_t(q[i])<<32)|q[i+1]);
}
unsigned special(double x) {
    bool neg=std::signbit(x);
    switch(std::fpclassify(x)) {
        case FP_NAN: return 64;
        case FP_INFINITE: return neg?16:32;
        case FP_ZERO: return neg?4:8;
        case FP_SUBNORMAL: return neg?1:2;
        default: return 0;
    }
}
uint8_t byte(const Quad& q,unsigned index) {
    return uint8_t(q[index/4]>>(24-8*(index%4)));
}
template<class F> Quad bytes(F fn) {
    Quad q{};
    for(unsigned i=0;i<16;++i) q[i/4]=(q[i/4]<<8)|uint8_t(fn(i));
    return q;
}
}
void Spu::step(Ppu* cpu) {
        if(stopped) return;
        if(interrupts_enabled && (event_mask&reservation_event)) observe_reservation_loss();
        if(interrupts_enabled && decrementer_running && (event_mask&timer_event) && !(events&timer_event))
            sample_decrementer(read_ticks());
        if(interrupts_enabled && (events&event_mask)) {
            srr0=pc;
            pc=0;
            interrupts_enabled=false;
        }
        if(pc&3) throw std::runtime_error("unaligned SPU PC");
        const U32 op=word(pc);
        auto& dst=reg[op&127];
        const auto& src=reg[(op>>7)&127];
        const U32 imm=static_cast<std::int32_t>(op<<8)>>22;
        const U32 addr=(src[0]+imm*16)&0x3fff0;
        const auto code=op>>21,channel=(op>>7)&127;
        const auto ri16=code&~3u,ri10=code&~7u;
        const auto& rhs=reg[(op>>14)&127];
        auto i16=(op>>7)&65535;
        auto i7=(op>>14)&127;
        auto next=(pc+4)&0x3fffc;
        waiting=false;
        if((op>>14)==0) { stopped=true; stop_code=op; }
        else if(code==0x00c) dst=channel==0?branch_history_control:Quad{};
        else if(code==0x10c) {
            if(!channel) branch_history_control=dst;
        } else if(code==0x253) {
            auto sum=[](U32 n) {return (n>>24)+((n>>16)&255)+((n>>8)&255)+(n&255);};
            for(unsigned i=0;i<4;i++) dst[i]=(sum(rhs[i])<<16)|sum(src[i]);
        } else if(code==0x1b8 || code==0x1b9 || code==0x3d4) {
            for(unsigned i=0;i<4;++i) {
                if(code==0x3d4) dst[i]=interpolate(src[i],rhs[i]);
                else {
                    if(!(src[i]&0x7f800000)) fpscr[0]|=1u<<(11-i);
                    dst[i]=estimate(src[i],code==0x1b9);
                }
            }
        } else if((code>=0x2cc && code<=0x2ce) || (code>>2)==0xd7 ||
                  code==0x3b8 || code==0x3b9 || code==0x3bf ||
                  code==0x2c3 || code==0x2cb || code==0x3c3 || code==0x3cb) {
            Quad result{};
            for(unsigned i:{0u,2u}) {
                double a=pair_value(src,i),b=pair_value(rhs,i),acc=pair_value(dst,i);
                double v=0;
                switch(code) {
                case 0x2cc:v=a+b;break;
                case 0x2cd:v=a-b;break;
                case 0x2ce:v=a*b;break;
                case 0x35c:v=std::fma(a,b,acc);break;
                case 0x35d:v=std::fma(a,b,-acc);break;
                case 0x35e:v=-std::fma(a,b,-acc);break;
                case 0x35f:v=-std::fma(a,b,acc);break;
                case 0x3b8:v=double(std::bit_cast<float>(src[i]));break;
                case 0x3b9:result[i]=std::bit_cast<U32>(float(a));continue;
                default:
                    if(code&8) {a=std::abs(a);b=std::abs(b);}
                    bool match=code==0x3bf?(special(pair_value(src,i))&i7)!=0:
                               (code&256)?a==b:a>b;
                    result[i]=result[i+1]=match?UINT32_MAX:0;
                    continue;
                }
                auto bits=std::bit_cast<uint64_t>(v);
                result[i]=U32(bits>>32);
                result[i+1]=U32(bits);
            }
            dst=result;
        }
        else if(code==0x258 || code==0x2d8 || code==0x3d8 ||
                ri10==0x278 || ri10==0x2f8 || ri10==0x3f8) {
            auto a=src[0],b=(code&0x20)?imm:rhs[0];
            if(code>=0x3d8?a==b:code>=0x2d8?a>b:int32_t(a)>int32_t(b))
                throw std::runtime_error("SPU conditional halt");
        }
        else if(code==0x00d && channel==29) {
            if(inbox.empty()) {waiting=true; return;}
            dst={inbox.front(),0,0,0};
            inbox.pop_front();
        } else if(code==0x10d && (channel==28 || channel==30)) {
            auto& slot=channel==28?outbox:interrupt;
            if(slot) {waiting=true; return;}
            slot=dst[0];
        } else if(code==0x00f && channel>=28 && channel<=30) {
            dst={channel==29?U32(inbox.size()):U32(!(channel==28?outbox:interrupt)),0,0,0};
        } else if(code==0xd || code==0xf || code==0x10d) {
            if(!channel_op(cpu,code,channel,dst)) {waiting=true;return;}
        } else if((code&~3u)==0x190 || (code&~3u)==0x100 || (code&~3u)==0x108) {
            auto kind=code&~3u;
            if(kind==0x190 || ((dst[0]!=0)==(kind==0x108)))
                next=(pc+4u*U32(int16_t(op>>7)))&0x3fffc;
        } else if(code==2 || code==3) {
            std::atomic_thread_fence(std::memory_order_seq_cst);
        } else if(code==0x1ac || (code&~31u)==0x80) { // Branch-target hints
            auto target=code==0x1ac?src[0]:(code&16?pc:0)+4*i16;
#if defined(__GNUC__)
            __builtin_prefetch(ls.data()+(target&0x3fffc));
#else
            (void)target;
#endif
        } else if(code==0x001 || code==0x201) { // LNOP / NOP
            pc=next;
            return;
        }
        else if((code&~15u)==0x210) dst.fill((op>>7)&0x3ffff); // ila
        else if(ri16==0x208) dst.fill(i16<<16);
        else if(ri16==0x20c) dst.fill(i16|(i16<<16));
        else if(ri16==0x304) {for(auto& x:dst) x|=i16;}
        else if(ri16==0x194) dst=bytes([&](unsigned i){return i16&(0x8000u>>i)?255:0;});
        else if(ri16==0x180 || ri16==0x188 || ri16==0x198) {
            if(ri16!=0x180) dst={next,0,0,0};
            next=((ri16==0x198?pc:0)+i16*4)&0x3fffc;
        } else if(code==0x1a8 || code==0x1a9 || code==0x1aa || code==0x1ab || (code>=0x128 && code<=0x12b)) {
            auto target=code==0x1aa?srr0:src[0]&0x3fffc;
            bool nonzero=code&2?uint16_t(dst[0])!=0:dst[0]!=0;
            bool taken=code==0x1ab?(events&event_mask)!=0:code>=0x1a8 || nonzero==bool(code&1);
            if((i7&0x30)==0x30) throw std::runtime_error("invalid SPU interrupt control");
            if(code==0x1a9 || code==0x1ab) dst={next,0,0,0};
            if(taken) {
                if(i7&0x30) interrupts_enabled=(i7&0x10)!=0;
                next=target;
            }
        } else if(ri16==0x110 || ri16==0x118) {
            if(((dst[0]&65535)!=0)==(ri16==0x118)) next=(pc+i16*4)&0x3fffc;
        } else if(ri16==0x184 || ri16==0x19c || ri16==0x104 || ri16==0x11c ||
                  code==0x1c4 || code==0x144) {
            auto local=(code==0x1c4 || code==0x144?src[0]+rhs[0]:
                        i16*4+((ri16&0x18)?pc:0))&0x3fff0;
            if(code&0x80) dst=load_quad(local); else store_quad(local,dst);
        } else if((code&~127u)==0x580) { // shufb, RT is the control register
            reg[(op>>21)&127]=spu_shuffle::execute(src,rhs,dst);
        } else if((op>>28)>=13) { // FNMS, FMA, FMS: RT in bits 4:10, RC in low 7 bits
            Quad result;
            for(unsigned i=0;i<4;++i)
                result[i]=spu_single::fused(src[i],rhs[i],dst[i],op>>28,fpscr[i]);
            reg[code&127]=result;
        } else if((code&~127u)==0x400) {
            Quad result;
            for(unsigned i=0;i<4;i++) result[i]=(src[i]&~dst[i])|(rhs[i]&dst[i]);
            reg[(op>>21)&127]=result;
        } else if((code&~3u)==0x1f4 || (code&~3u)==0x1d4) {
            unsigned n=1u<<(code&3),off=(src[0]+(code>=0x1f4?i7:rhs[0]))&(16-n);
            dst=bytes([&](unsigned i){return i>=off && i<off+n?(n>=4?0:4-n)+i-off:16+i;});
        } else if(((code&~3u)==0x1fc || (code&~3u)==0x1dc || (code&~3u)==0x1cc) && (code&3)!=2) {
            auto n=code>=0x1fc?i7:code>=0x1dc?rhs[0]:rhs[0]>>3;
            using Motion=spu_shuffle::Motion;
            const auto kind=(code&3)==0?Motion::rotate_left:(code&3)==1?Motion::shift_right:Motion::shift_left;
            dst=spu_shuffle::motion(src,kind,n);
        } else if(code==0x1b0 || code==0x1b1 || code==0x1b2) {
            auto width=4u>>(code&3),bits=0u;
            for(unsigned i=width-1;i<16;i+=width) bits=(bits<<1)|(byte(src,i)&1);
            dst={bits,0,0,0};
        } else if(code>=0x1b4 && code<=0x1b6) {
            unsigned width=4u>>(code&3);
            dst=bytes([&](unsigned i){return 0u-((src[0]>>(16/width-1-i/width))&1);});
        } else if(((code&~3u)==0x1d8 || (code&~3u)==0x1f8) && (code&3)!=2) {
            auto n=code>=0x1f8?i7:rhs[0];
            bool right=(code&3)==1;
            unsigned shift=(right?-n:n)&7;
            Quad result=src;
            if(shift) for(unsigned i=0;i<4;++i) {
                if(right) result[i]=(src[i]>>shift)|(i?src[i-1]<<(32-shift):0);
                else result[i]=(src[i]<<shift)|((i==3 && (code&3))?0:src[(i+1)&3]>>(32-shift));
            }
            dst=result;
        } else if(ri10==0xe8 || ri10==0x68 || ri10==0x268 || ri10==0x2e8 || ri10==0x3e8 ||
                  code==0xc8 || code==0x48 || code==0x248 || code==0x2c8 || code==0x3c8) {
            auto kind=ri10&~0x20u;
            for(unsigned i=0;i<4;i++) {
                U32 result=0;
                for(auto shift:{0,16}) {
                    uint16_t a=src[i]>>shift,b=(ri10&0x20)?imm:rhs[i]>>shift;
                    uint16_t value=kind==0xc8?a+b:kind==0x48?b-a:kind==0x248?-(int16_t(a)>int16_t(b)):
                        kind==0x2c8?-(a>b):-(a==b);
                    result|=U32(value)<<shift;
                }
                dst[i]=result;
            }
        } else if(ri10==0x270 || ri10==0x2f0 || ri10==0x3f0 || code==0x250 ||
                  code==0x2d0 || code==0x3d0 || code==0x053 || code==0x0d3) {
            dst=bytes([&](unsigned i){
                int a=byte(src,i),b=(ri10&0x20)?uint8_t(imm):byte(rhs,i);
                if(code==0x53) return std::abs(a-b);
                if(code==0xd3) return (a+b+1)/2;
                return ri10<0x280?-(int8_t(a)>int8_t(b)):ri10<0x300?-(a>b):-(a==b);
            });
        } else if(ri10==0xa8 || ri10==0xb0 || ri10==0x28 || ri10==0x30 || ri10==0x228 || ri10==0x230) {
            auto mask=(ri10&8)?(imm&65535)*0x10001u:(imm&255)*0x1010101u;
            for(unsigned i=0;i<4;i++) dst[i]=ri10<0x80?src[i]|mask:ri10<0x200?src[i]&mask:src[i]^mask;
        } else if((code&~127u)==0x600) {
            Quad result;
            for(unsigned i=0;i<4;++i)
                result[i]=U32(int16_t(src[i])*int16_t(rhs[i]))+dst[i];
            reg[code&127]=result;
        } else if(code==0x3c5 || code==0x3c6 || code==0x3ce || code==0x3c7 ||
                  code==0x346 || code==0x34e) {
            for(unsigned i=0;i<4;i++) {
                auto a=src[i],b=rhs[i];
                if(code==0x3c5) dst[i]=((a>>16)*uint16_t(b))<<16;
                else if(code==0x3c7) dst[i]=U32((int16_t(a)*int16_t(b))>>16);
                else {
                    auto product=(code&8)?(a>>16)*(b>>16):U32(int16_t(a>>16)*int16_t(b>>16));
                    dst[i]=product+((code&128)?0:dst[i]);
                }
            }
        } else if(ri10==0x3a0 || ri10==0x3a8 || code==0x3c4 || code==0x3cc) {
            for(unsigned i=0;i<4;i++) {
                U32 a=src[i],b=(ri10&32)?imm:rhs[i];
                dst[i]=(code&8)?U32(uint16_t(a))*U32(uint16_t(b)):U32(int16_t(a)*int16_t(b));
            }
        } else if(code==0x2a6) { // XSWD extends the low word of each doubleword.
            dst={0u-(src[1]>>31),src[1],0u-(src[3]>>31),src[3]};
        } else if(code==0x2b6) {
            dst=bytes([&](unsigned i){return i%2?byte(src,i):0u-(byte(src,i+1)>>7);});
        } else if((code&~3u)==0x5c || (code&~3u)==0x7c) {
            for(unsigned i=0;i<4;i++) {
                U32 result=0;
                for(unsigned shift:{0u,16u}) {
                    auto value=uint16_t(src[i]>>shift);
                    auto amount=code>=0x7c?i7:rhs[i]>>shift;
                    U32 out=0;
                    switch(code&3) {
                    case 0:out=std::rotl(value,int(amount&15));break;
                    case 1:out=U32(value)>>((-amount)&31);break;
                    case 2:out=U32(int32_t(int16_t(value))>>((-amount)&31));break;
                    case 3:out=U32(value)<<(amount&31);break;
                    }
                    result|=U32(uint16_t(out))<<shift;
                }
                dst[i]=result;
            }
        } else if(code>=0x2c4 && code<=0x2c6) { // FA, FS, FM
            for(unsigned i=0;i<4;++i)
                dst[i]=code==0x2c6?spu_single::multiply(src[i],rhs[i],fpscr[i]):
                                   spu_single::add_sub(src[i],rhs[i],code==0x2c5,fpscr[i]);
        } else if(code==0x398) { // FSCRRD, reserved bits are kept zero
            dst=fpscr;
        } else if(code==0x3ba) { // FSCRWR, RT is a false target and is not changed
            constexpr Quad used{0x00000f07,0x00003f07,0x00003f07,0x00000f07};
            for(unsigned i=0;i<4;++i) fpscr[i]=src[i]&used[i];
        } else if((op>>22)==0x1da || (op>>22)==0x1db) { // CSFLT, CUFLT
            const unsigned scale=155u-((op>>14)&255);
            for(unsigned i=0;i<4;++i)
                dst[i]=scale<=127?spu_single::from_fixed(src[i],scale,(op>>22)&1,fpscr[i]):0;
        } else if((op>>22)==0x1d8 || (op>>22)==0x1d9) { // CFLTS, CFLTU (RI8)
            const unsigned i8=(op>>14)&255,scale=173u-i8;
            // Outside 0..127 the result is architecturally undefined:
            // choose zero without allowing an invalid shift or a host trap.
            const bool uns=(op>>22)&1;
            for(unsigned i=0;i<4;++i)
                dst[i]=scale<=127?spu_single::to_fixed(src[i],scale,uns):0;
        } else if(code==0x3c2 || code==0x3ca || code==0x2c2 || code==0x2ca) {
            // fceq, fcmeq, fcgt, fcmgt. Comparisons raise no FPSCR flags.
            bool magnitude=code&8, equal=code&0x100;
            for(unsigned i=0;i<4;++i) {
                auto a=spu_single::order_key(src[i],magnitude),b=spu_single::order_key(rhs[i],magnitude);
                dst[i]=(equal?a==b:a>b)?UINT32_MAX:0;
            }
        } else if(code==0x1f0) {
            dst={src[0]|src[1]|src[2]|src[3],0,0,0};
        } else if(code==0x2b4) {
            dst=bytes([&](unsigned i){return std::popcount(byte(src,i));});
        } else if(ri10==0xa0 || ri10==0x20 || ri10==0x220 || ri10==0x60 ||
                  ri10==0x260 || ri10==0x2e0 || ri10==0x3e0) {
            for(unsigned i=0;i<4;++i) {
                auto x=src[i];
                switch(ri10) {
                case 0xa0: dst[i]=x&imm; break;
                case 0x20: dst[i]=x|imm; break;
                case 0x220: dst[i]=x^imm; break;
                case 0x60: dst[i]=imm-x; break;
                case 0x260: dst[i]=0u-(int32_t(x)>int32_t(imm)); break;
                case 0x2e0: dst[i]=0u-(x>imm); break;
                case 0x3e0: dst[i]=0u-(x==imm); break;
                }
            }
        } else if((op>>23)==0x81) dst.fill(static_cast<std::int16_t>(op>>7)); // IL
        else if((op>>24)==0x1c) { // AI
            for(unsigned i=0;i<4;++i) dst[i]=src[i]+imm;
        } else if((op>>24)==0x34) { // LQD
            dst=load_quad(addr);
        } else if((op>>24)==0x24) { // STQD
            store_quad(addr,dst);
        } else {
            for(unsigned i=0;i<4;++i) {
                auto a=src[i],b=reg[(op>>14)&127][i];
                switch(code) {
                case 0x58: dst[i]=std::rotl(a,int(b&31));break;
                case 0x59: dst[i]=U32(uint64_t(a)>>((-b)&63));break;
                case 0x5a: dst[i]=U32(int64_t(int32_t(a))>>((-b)&63));break;
                case 0x5b: dst[i]=U32(uint64_t(a)<<(b&63));break;
                case 0x78: dst[i]=std::rotl(a,int(i7&31));break;
                case 0x2a5: dst[i]=std::countl_zero(a);break;
                case 0x240: dst[i]=0u-(int32_t(a)>int32_t(b));break;
                case 0x2c0: dst[i]=0u-(a>b);break;
                case 0x2c1: dst[i]=a&~b;break;
                case 0x2c9: dst[i]=a|~b;break;
                case 0x249: dst[i]=~(a^b);break;
                case 0x049: dst[i]=~(a|b);break;
                case 0x0c9: dst[i]=~(a&b);break;
                case 0x2ae: dst[i]=U32(int16_t(a));break;
                case 0x79: dst[i]=U32(uint64_t(a)>>((-i7)&63)); break;
                case 0x7a: dst[i]=U32(int64_t(int32_t(a))>>((-i7)&63)); break;
                case 0x7b: dst[i]=U32(uint64_t(a)<<(i7&63)); break;
                case 0xc0: dst[i]=a+b; break;
                case 0x40: dst[i]=b-a; break;
                case 0xc1: dst[i]=a&b; break;
                case 0x41: dst[i]=a|b; break;
                case 0x241: dst[i]=a^b; break;
                case 0x0c2: dst[i]=a+b<a;break;
                case 0x042: dst[i]=b>=a;break;
                case 0x340: dst[i]=a+b+(dst[i]&1);break;
                case 0x341: dst[i]=b+~a+(dst[i]&1);break;
                case 0x342: dst[i]=U32((uint64_t(a)+b+(dst[i]&1))>>32);break;
                case 0x343: dst[i]=U32((uint64_t(b)+~a+(dst[i]&1))>>32);break;
                case 0x3c0: dst[i]=a==b?UINT32_MAX:0; break;
                default: throw std::runtime_error("unsupported SPU opcode "+std::to_string(code));
                }
            }
        }
        pc=next;
    }
}
