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
        if((a&0x28006000u) || (e&2))
            throw std::runtime_error("unsupported GCM vertex predicate or indexing");
        const bool paired=opcode && scalar;
        const unsigned dest=(e>>2)&31;
        struct Write { Id value{}; uint64_t reads{}; unsigned mask{},temp{63}; bool result{}; };
        std::array<Write,2> writes{};
        for(unsigned lane=0;lane<2;++lane) {
            const bool is_scalar=lane==1;
            if(!(is_scalar?scalar:opcode)) continue;
            auto& out=writes[lane];
            auto src=[&](unsigned slot) {
                unsigned bits=slot==0?((c&255)<<9)|(d>>23):
                              slot==1?(d>>6)&0x1ffff:((d&63)<<11)|(e>>21);
                Id id;
                switch(bits&3) {
                case 1: {
                    const unsigned r=(bits>>2)&63;
                    out.reads|=uint64_t{1}<<r;id=temps[r];break;
                }
                case 2:id=b.input((c>>8)&15);break;
                case 3:id=b.literal(program.constants[(c>>12)&511]);break;
                default:throw std::runtime_error("invalid GCM vertex source");
                }
                unsigned sw=0;
                for(unsigned i=0;i<4;i++) sw|=((bits>>(14-2*i))&3)<<(i*2);
                return b.source(id,sw,bits&65536,a&(1u<<(21+slot)));
            };
            Id v;
            if(is_scalar) {
                switch(scalar) {
                case 2:case 3:v=b.reciprocal(src(2),scalar==3);break; // RCP, RCC
                case 4:v=b.scalar_approximation(src(2),Builder::ScalarApprox::InverseSqrt);break;
                case 13:v=b.scalar_approximation(src(2),Builder::ScalarApprox::Log2);break;
                case 14:v=b.scalar_approximation(src(2),Builder::ScalarApprox::Exp2);break;
                default:throw std::runtime_error("unsupported GCM vertex scalar opcode "+std::to_string(scalar));
                }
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
            out.value=(a&(1<<26))?b.clamp(v):v;
            const unsigned top=is_scalar?20:16;
            for(unsigned i=0;i<4;++i) out.mask|=((e>>(top-i))&1)<<i;
            out.temp=is_scalar?(e>>7)&63:(a>>15)&63;
            // Result selectors share one index. In a pair, a non-sentinel
            // lower scalar temp may share the *vector result's* index field.
            // Bit 12 is also the high scalar-temp bit; avoid ambiguous forms.
            if(is_scalar && dest!=31 && out.temp!=63 &&
               !(paired && writes[0].result && out.temp<32))
                throw std::runtime_error("unsupported GCM scalar dual destination");
            out.result=is_scalar?(dest!=31 && out.temp==63):((a>>30)&1)!=0;
        }
        if(paired) {
            const auto& v=writes[0];const auto& s=writes[1];
            if(v.result && (v.temp!=63 || dest==31))
                throw std::runtime_error("unsupported GCM paired vertex destination");
            if((v.mask&s.mask) && ((v.result && s.result) || (v.temp!=63 && v.temp==s.temp)))
                throw std::runtime_error("unsupported GCM paired vertex write conflict");
            const auto dependency=[](const Write& read,const Write& write) {
                return write.temp!=63 && write.mask && ((read.reads>>write.temp)&1);
            };
            if(dependency(v,s) || dependency(s,v))
                throw std::runtime_error("unsupported GCM paired vertex register dependency");
        }
        // Both slots have now read the pre-instruction values. Independent or
        // proven-disjoint writes may be committed without inventing a priority.
        for(const auto& out:writes) if(out.value && out.mask) {
            if(out.result) {
                if(dest==0) position_mask|=out.mask;
                results[dest]=b.merge(results[dest],out.value,out.mask);
            }
            if(out.temp!=63) temps[out.temp]=b.merge(temps[out.temp],out.value,out.mask);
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
