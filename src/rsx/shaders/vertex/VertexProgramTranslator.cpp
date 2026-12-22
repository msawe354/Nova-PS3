#include "rsx/shaders/spirv/SPIRVBuilder.hpp"
#include <cmath>
namespace nova::rsx {
Shader translate_vertex(const Context& ctx) {
    Builder b(false);
    std::array<Id,64> temps{};
    std::array<Id,32> results{};
    unsigned position_mask=0;
    auto& program=ctx.vertex;
    for(unsigned pc=program.start;;pc++) {
        if(pc>=program.capacity || !program.valid.test(pc))
            throw std::runtime_error("invalid GCM unterminated vertex shader");
        auto [a,c,d,e]=program.code[pc];
        const unsigned opcode=(c>>22)&31,scalar=c>>27;
        if((opcode && scalar) || (a&0x28006000u) || (e&2))
            throw std::runtime_error("unsupported GCM vertex predicate, pairing or indexing");
        if(opcode || scalar) {
            auto src=[&](unsigned slot) {
                unsigned bits=slot==0?((c&255)<<9)|(d>>23):
                              slot==1?(d>>6)&0x1ffff:((d&63)<<11)|(e>>21);
                Id id;
                switch(bits&3) {
                case 1:id=temps[(bits>>2)&63];break;
                case 2:id=b.input((c>>8)&15);break;
                case 3:id=b.literal(program.constants[(c>>12)&511]);break;
                default:throw std::runtime_error("invalid GCM vertex source");
                }
                unsigned sw=0;
                for(unsigned i=0;i<4;i++) sw|=((bits>>(14-2*i))&3)<<(i*2);
                return b.source(id,sw,bits&65536,a&(1u<<(21+slot)));
            };
            Id v;
            if(scalar) {
                if(scalar!=2 && scalar!=3) throw std::runtime_error("unsupported GCM vertex scalar opcode "+std::to_string(scalar));
                v=b.reciprocal(src(2),scalar==3);
            } else {
                unsigned op;
                switch(opcode) {
                case 1:case 2:case 3:case 4:case 5:op=opcode;break;
                case 6:op=5;break; // DPH: shares DP3 operands, then adds src1.w.
                case 7:case 8:case 9:case 10:op=opcode-1;break;
                case 11:case 12:op=opcode-1;break; // SLT, SGE
                case 14:case 15:op=opcode+2;break;
                case 16:op=15;break; // SEQ
                case 18:op=13;break; // SGT
                case 19:op=12;break; // SLE
                case 20:op=14;break; // SNE
                default:throw std::runtime_error("unsupported GCM vertex opcode "+std::to_string(opcode));
                }
                Id x=src(0),y=0,z=0;
                if(op>=2 && op<=15) y=src(op==3?2:1);
                if(op==4) z=src(2);
                v=opcode==6?b.homogeneous_dot(x,y):b.arithmetic(op,x,y,z);
            }
            if(a&(1<<26)) v=b.clamp(v);
            unsigned mask=0;
            const unsigned top=scalar?20:16;
            for(unsigned i=0;i<4;++i) mask|=((e>>(top-i))&1)<<i;
            const auto dest=(e>>2)&31,temp=scalar?(e>>7)&63:(a>>15)&63;
            // PSL1GHT scalar encodings use all six temp bits for the no-temp
            // sentinel; upper-bank temps also set bit 12 but have no result.
            if(scalar && dest!=31 && temp!=63) throw std::runtime_error("unsupported GCM scalar dual destination");
            const bool result=scalar?(dest!=31 && temp==63):((a>>30)&1)!=0;
            if(result) {
                if(dest==0) position_mask|=mask;
                results[dest]=b.merge(results[dest],v,mask);
            }
            if(temp!=63) temps[temp]=b.merge(temps[temp],v,mask);
        }
        if(e&1) break;
    }
    if(position_mask!=15) throw std::runtime_error("invalid GCM incomplete position");
    auto reg=[&](unsigned offset) {
        auto v=std::bit_cast<float>(ctx.registers[offset/4]);
        if(!std::isfinite(v)) throw std::runtime_error("invalid GCM viewport");
        return v;
    };
    // Fold the RSX scale and translation into clip coordinates. Vulkan
    // uses the whole render target as a positive-height viewport.
    auto w=float(ctx.registers[0x200/4]>>16),h=float(ctx.registers[0x204/4]>>16);
    if(!w || !h) throw std::runtime_error("invalid GCM viewport dimensions");
    auto scale=b.value(2*reg(0xa30)/w,2*reg(0xa34)/h,reg(0xa38),1);
    auto bias=b.value(2*reg(0xa20)/w-1,2*reg(0xa24)/h-1,reg(0xa28),0);
    auto ww=b.source(results[0],255,false,false);
    b.output(0,b.op(129,{b.op(133,{scale,results[0]}),b.op(133,{bias,ww})}),true);
    for(unsigned i=1;i<=15;i++) if(results[i]) b.output(i,results[i]);
    return b.finish();
}
}
