#include "cpu/ppu/PPU.hpp"

namespace nova {
void Ppu::step() {
        if (pc & 3) throw std::runtime_error("unaligned instruction");
        const Word op = fetch(pc);
        const auto t = (op >> 21) & 31;
        const auto a = (op >> 16) & 31;
        const Address base = a ? gpr[a] : 0;
        const Address imm = static_cast<std::int16_t>(op);
        Address next = pc + 4;
        auto compare=[&](unsigned field,auto lhs,auto rhs) {
            unsigned shift=28-4*field;
            Word flags=(lhs<rhs?8u:lhs>rhs?4u:2u)|summary_overflow;
            cr=(cr&~(15u<<shift))|(flags<<shift);
        };
        auto record=[&](Address x){ compare(0,int64_t(x),int64_t(0)); };
        switch (op >> 26) {
        case 10:
            if(t&2) throw std::runtime_error("reserved cmpli");
            compare(t>>2,(t&1)?gpr[a]:Address(Word(gpr[a])),Address(op&65535));
            break;
        case 25: gpr[a]=gpr[t]|Address((op&65535)<<16); break;
        case 26: gpr[a]=gpr[t]^(op&65535); break;
        case 27: gpr[a]=gpr[t]^Address((op&65535)<<16); break;
        case 28: case 29:
            gpr[a]=gpr[t]&(Address(op&65535)<<((op>>26)==29?16:0));
            record(gpr[a]);
            break;
        case 30: {
            unsigned sh=((op>>11)&31)|((op&2)<<4);
            unsigned mb=((op>>6)&31)|(op&32);
            auto v=std::rotl(gpr[t],int(sh));
            Address mask=~Address(0)>>mb;
            switch((op>>2)&7) {
            case 0: gpr[a]=v&mask; break;
            case 1: gpr[a]=v&(~Address(0)<<(63-mb)); break;
            case 2: case 3:
                mask=mb+sh<=63?mask&(~Address(0)<<sh):mask|(~Address(0)<<sh);
                gpr[a]=(v&mask)|(((op>>2)&1)?(gpr[a]&~mask):0);
                break;
            default: throw std::runtime_error("unsupported rotate");
            }
            if(op&1) record(gpr[a]);
            break;
        }
        case 20: case 21: case 23: {
            unsigned mb=(op>>6)&31,me=(op>>1)&31,s=(op>>11)&31;
            Word left=~Word(0)>>mb,right=~Word(0)<<(31-me);
            Address mask=mb<=me?(left&right):(left|right);
            Word v=std::rotl(Word(gpr[t]),int((op>>26)==23?(gpr[s]&31):s));
            gpr[a]=(v&mask)|((op>>26)==20?(gpr[a]&~mask):0);
            if(op&1) record(gpr[a]);
            break;
        }
        case 34: case 38: case 40: case 42: case 44: {
            unsigned primary=op>>26, width=primary<40?1:2;
            auto ptr=base+imm;
            if(primary==38 || primary==44) {
                pages.require(ptr,width,MemoryManager::Write);
                if(width==2) memory[ptr]=gpr[t]>>8;
                memory[ptr+width-1]=gpr[t];
            } else {
                pages.require(ptr,width,MemoryManager::Read);
                Word value=width==1?memory[ptr]:(memory[ptr]<<8)|memory[ptr+1];
                gpr[t]=primary==42?Address(int16_t(value)):value;
            }
            break;
        }
        case 31: {
            const auto b=(op>>11)&31;
            if(op&1) throw std::runtime_error("record form unsupported");
            switch((op>>1)&1023) {
            case 0: case 32:
                if(t&2) throw std::runtime_error("reserved compare");
                if(op&64) compare(t>>2,(t&1)?gpr[a]:Address(Word(gpr[a])),(t&1)?gpr[b]:Address(Word(gpr[b])));
                else compare(t>>2,(t&1)?int64_t(gpr[a]):int64_t(int32_t(gpr[a])),
                             (t&1)?int64_t(gpr[b]):int64_t(int32_t(gpr[b])));
                break;
            case 986: gpr[a]=int32_t(gpr[t]); break;
            case 922: gpr[a]=int16_t(gpr[t]); break;
            case 954: gpr[a]=int8_t(gpr[t]); break;
            case 23: gpr[t]=load(base+gpr[b]); break;
            case 151: store(base+gpr[b],Word(gpr[t])); break;
            case 266: gpr[t]=gpr[a]+gpr[b]; break;
            case 40: gpr[t]=gpr[b]-gpr[a]; break;
            case 444: gpr[a]=gpr[t]|gpr[b]; break;
            case 316: gpr[a]=gpr[t]^gpr[b]; break;
            case 28: gpr[a]=gpr[t]&gpr[b]; break;
            case 339: case 467: {
                auto spr=a+32*b;
                if(spr!=8 && spr!=9) throw std::runtime_error("unknown SPR");
                auto& reg=spr==8?lr:ctr;
                if((op>>1&1023)==339) gpr[t]=reg;
                else reg=gpr[t];
                break;
            }
            default: throw std::runtime_error("unsupported X form");
            }
            break;
        }
        case 58: case 62: { // ld, ldu, std, stdu
            bool update=op&1, read=(op>>26)==58;
            if((op&2) || (update && (!a || (read && a==t))))
                throw std::runtime_error("invalid DS form");
            Address ptr=base+static_cast<std::int16_t>(op&0xfffc);
            pages.require(ptr,8,read?MemoryManager::Read:MemoryManager::Write);
            if(read) gpr[t]=(Address(load(ptr))<<32)|load(ptr+4);
            else { store(ptr,gpr[t]>>32); store(ptr+4,Word(gpr[t])); }
            if(update) gpr[a]=ptr;
            break;
        }
        case 11: { // cmpi
            if (t & 2) throw std::runtime_error("reserved cmpi field");
            const std::int64_t lhs = (t & 1)
                ? static_cast<std::int64_t>(gpr[a]) : static_cast<std::int32_t>(gpr[a]);
            const auto rhs = static_cast<std::int16_t>(op);
            const Word flags = (lhs < rhs ? 8u : lhs > rhs ? 4u : 2u) | summary_overflow;
            const unsigned shift = 28 - (t >> 2) * 4;
            cr = (cr & ~(15u << shift)) | (flags << shift);
            break;
        }
        case 16: // bc
        case 19: { // bclr, bcctr
            const bool indirect = (op >> 26) == 19;
            const auto xo = (op >> 1) & 1023;
            if (indirect && xo != 16 && !(xo == 528 && (t & 4)))
                throw std::runtime_error("unsupported branch");
            const Address disp = static_cast<std::int16_t>(op & 0xfffc);
            const Address target = indirect ? ((xo == 16 ? lr : ctr) & ~Address{3})
                : ((op & 2 ? 0 : pc) + disp);
            if (!(t & 4)) --ctr;
            const bool count = (t & 4) || ((ctr == 0) == bool(t & 2));
            const bool condition = (t & 16) || (bool(cr & (0x80000000u >> a)) == bool(t & 8));
            if (op & 1) lr = next;
            if (count && condition) next = target;
            break;
        }
        case 14: gpr[t] = base + imm; break; // addi
        case 15: gpr[t] = base + (imm << 16); break; // addis
        case 24: gpr[a] = gpr[t] | (op & 0xffff); break; // ori
        case 32: gpr[t] = load(base + imm); break; // lwz
        case 36: store(base + imm, static_cast<Word>(gpr[t])); break; // stw
        case 18: { // b, ba, bl, bla
            const Address offset = static_cast<std::int32_t>((op & 0x03fffffc) << 6) >> 6;
            if (op & 1) lr = next;
            next = (op & 2 ? 0 : pc) + offset;
            break;
        }
        default: throw std::runtime_error("unsupported PPU opcode");
        }
        pc = next;
    }

}
