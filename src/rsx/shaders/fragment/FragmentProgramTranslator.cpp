#include "rsx/shaders/spirv/SPIRVBuilder.hpp"
#include "cpu/ppu/PPU.hpp"

namespace nova::rsx {
namespace {
unsigned operands(unsigned opcode) {
    switch(opcode) {
    case 0:return 0;
    case 1:case 16:case 17:case 23:case 24:case 26:case 28:case 29:return 1;
    case 2:case 3:case 5:case 6:case 7:case 8:case 9:
    case 10:case 11:case 12:case 13:case 14:case 15:return 2;
    case 4:return 3;
    default:throw std::runtime_error("unsupported GCM fragment opcode "+std::to_string(opcode));
    }
}
bool has_data(Quad q) {
    for(unsigned i=1;i<=operands((q[0]>>24)&63);++i) if((q[i]&3)==2) return true;
    return false;
}
}
Shader translate_fragment(const Context& ctx,std::span<const Quad> code) {
    Builder b(true);
    std::array<Id,128> r{};
    for(size_t pc=0;;pc++) {
        if(pc>=code.size() || pc>=512) throw std::runtime_error("invalid GCM fragment end");
        Quad q=code[pc];
        auto header=q[0],opcode=(header>>24)&63;
        if((q[2]>>31) || (header&0x40000100u) || (opcode && ((q[1]>>18)&7)!=7))
            throw std::runtime_error("unsupported GCM fragment control flow");
        if(has_data(q) && ++pc>=code.size()) throw std::runtime_error("invalid GCM embedded constant");
        Id args[3]{};
        for(unsigned i=0;i<operands(opcode);i++) {
            auto bits=q[i+1];
            Id id;
            switch(bits&3) {
            case 0:id=r[(bits>>2)&127];break;
            case 1: {
                auto attr=(header>>13)&15;
                if(attr==0) {
                    // FragCoord.w is independent of origin and pixel-center modes.
                    // Do not treat the other WPOS lanes as ordinary guest varyings.
                    if(((bits>>9)&255)!=0xff) throw std::runtime_error("unsupported GCM fragment position components");
                    id=b.fragment_coord();
                } else if(attr==1 || attr==2) id=b.input(attr);
                else if(attr>=4 && attr<=12) id=b.input(attr+3);
                else throw std::runtime_error("unsupported GCM fragment input");
                break;
            }
            case 2:id=b.literal(code[pc]);break;
            default:throw std::runtime_error("invalid GCM fragment source");
            }
            args[i]=b.source(id,(bits>>9)&255,bits&(1<<17),bits&(1u<<(i?18:29)));
        }
        if(opcode) {
            Id value;
            if(opcode==23 || opcode==24) value=b.texture((header>>17)&15,args[0],opcode==24);
            else if(opcode==26) value=b.reciprocal(args[0],false);
            else if(opcode==28 || opcode==29)
                value=b.scalar_approximation(args[0],opcode==28?Builder::ScalarApprox::Exp2:Builder::ScalarApprox::Log2);
            else value=b.arithmetic(opcode,args[0],args[1],args[2]);
            auto scale=(q[2]>>28)&7;
            if(scale==4) throw std::runtime_error("invalid GCM result scale");
            if(scale) value=b.op(133,{value,b.splat(scale<4?float(1<<scale):1.f/(1<<(scale-4)))});
            if(header>>31) value=b.clamp(value);
            if(((header>>22)&3)>1) throw std::runtime_error("unsupported GCM fixed precision");
            if((header&128) || (header&(1u<<22))) value=b.op(116,{value});
            unsigned dest=(header>>1)&63;
            if(header&128) dest+=64;
            r[dest]=b.merge(r[dest],value,(header>>9)&15);
        }
        if(header&1) break;
    }
    auto color=r[(ctx.registers[0x1d60/4]&0x40)?0:64];
    if(!color) throw std::runtime_error("invalid GCM fragment color export");
    if(ctx.registers[0x304/4]) b.alpha_test(color,ctx.registers[0x308/4]);
    b.output(0,color);
    return b.finish();
}

std::vector<Quad> fragment_code(Ppu& p,const Context& ctx) {
    uint32_t token=ctx.registers[0x8e4/4];
    unsigned location=token&3;
    uint64_t offset=token&~3u;
    if((location!=1 && location!=2) || (offset&15)) throw std::runtime_error("invalid GCM fragment address");
    std::vector<Quad> code;
    auto read=[&]() {
        if(code.size()>=512 || offset+16>(location==1?Context::bytes:IoMap::limit))
            throw std::runtime_error("invalid GCM fragment range");
        auto ea=location==1?std::optional<uint32_t>(Context::local+offset):p.sysutil.gcm.translate(offset,true);
        if(!ea) throw std::runtime_error("unmapped GCM fragment address");
        Quad q;
        for(unsigned i=0;i<4;i++) q[i]=std::rotl(p.load(*ea+i*4),16);
        code.push_back(q);
        offset+=16;
        return q;
    };
    for(;;) {
        auto inst=read();
        if(has_data(inst)) read();
        if(inst[0]&1) return code;
    }
}
Pipeline translate(const Context& ctx,std::span<const Quad> fragments) {
    Pipeline result{translate_vertex(ctx),translate_fragment(ctx,fragments)};
    static_cast<PipelineView>(result).check_interface();
    return result;
}
}
