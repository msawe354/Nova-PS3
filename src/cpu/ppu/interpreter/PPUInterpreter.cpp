#include "cpu/ppu/PPU.hpp"
#include "timing/Timebase.hpp"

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
        case 48: case 49: case 50: case 51:
        case 52: case 53: case 54: case 55: {
            const auto primary=op>>26;
            bool update=primary&1,wide=primary&2,write=primary&4;
            if(update && !a) throw std::runtime_error("invalid floating point update");
            auto addr=base+imm;
            pages.require(addr,wide?8:4,write?MemoryManager::Write:MemoryManager::Read);
            if(write && wide) {
                auto bits=std::bit_cast<uint64_t>(fpr[t]);
                store(addr,bits>>32);
                store(addr+4,Word(bits));
            } else if(write) store(addr,std::bit_cast<Word>(float(fpr[t])));
            else if(wide) fpr[t]=std::bit_cast<double>((Address(load(addr))<<32)|load(addr+4));
            else fpr[t]=std::bit_cast<float>(load(addr));
            if(update) gpr[a]=addr;
            break;
        }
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
        case 33: case 37: {
            bool read=(op>>26)==33;
            if(!a || (read && a==t)) throw std::runtime_error("bad word update");
            if(read) gpr[t]=load(base+imm); else store(base+imm,gpr[t]);
            gpr[a]=base+imm;
            break;
        }
        case 34: case 35: case 38: case 39: case 40: case 41: case 42: case 43: case 44: case 45: {
            unsigned primary=(op>>26)&~1u, width=primary<40?1:2;
            bool update=(op>>26)&1;
            if(update && (!a || (a==t && primary!=38 && primary!=44)))
                throw std::runtime_error("bad update");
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
            if(update) gpr[a]=ptr;
            break;
        }
        case 31: {
            const auto b=(op>>11)&31;
            if(op&1) throw std::runtime_error("record form unsupported");
            switch((op>>1)&1023) {
            case 246: case 278: { // optional store/load cache hints
                auto addr=base+gpr[b];
#if defined(__GNUC__)
                if(addr<memory.size()) {
                    if(((op>>1)&1023)==246) __builtin_prefetch(memory.data()+addr,1);
                    else __builtin_prefetch(memory.data()+addr,0);
                }
#endif
                break;
            }
            case 1014: {
                auto addr=(base+gpr[b])&~Address(127);
                pages.require(addr,128,MemoryManager::Write);
                std::fill_n(memory.data()+addr,128,0);
                break;
            }
            case 87: case 215: {
                auto addr=base+gpr[b];
                bool read=((op>>1)&1023)==87;
                pages.require(addr,1,read?MemoryManager::Read:MemoryManager::Write);
                if(read) gpr[t]=memory[addr]; else memory[addr]=gpr[t];
                break;
            }
            case 21: case 149: {
                auto addr=base+gpr[b];
                bool read=((op>>1)&1023)==21;
                pages.require(addr,8,read?MemoryManager::Read:MemoryManager::Write);
                if(read) gpr[t]=Address(load(addr))<<32|load(addr+4);
                else { store(addr,gpr[t]>>32); store(addr+4,gpr[t]); }
                break;
            }
            case 19: case 144: {
                Word mask=0;
                for(unsigned i=0;i<8;i++) if(op&(4096u<<i)) mask|=15u<<(4*i);
                if(((op>>1)&1023)==19) gpr[t]=(op&0x100000)?(cr&mask):cr;
                else cr=(cr&~mask)|(Word(gpr[t])&mask);
                break;
            }
            case 371: {
                auto tb=a+32*b;
                if(tb!=268 && tb!=269) throw std::runtime_error("unknown time base register");
                gpr[t]=timebase()>>(tb==269?32:0);
                break;
            }
            case 233: gpr[t]=gpr[a]*gpr[b]; break;
            case 235: gpr[t]=int32_t(gpr[a]*gpr[b]); break;
            case 11: gpr[t]=(Address(Word(gpr[a]))*Word(gpr[b]))>>32; break;
            case 24: gpr[a]=Word(Address(Word(gpr[t]))<<(gpr[b]&63)); break;
            case 536: gpr[a]=Address(Word(gpr[t]))>>(gpr[b]&63); break;
            case 27: gpr[a]=(gpr[b]&64)?0:gpr[t]<<(gpr[b]&63); break;
            case 539: gpr[a]=(gpr[b]&64)?0:gpr[t]>>(gpr[b]&63); break;
            case 124: gpr[a]=~(gpr[t]|gpr[b]); break;
            case 60: gpr[a]=gpr[t]&~gpr[b]; break;
            case 26: gpr[a]=std::countl_zero(Word(gpr[t])); break;
            case 58: gpr[a]=std::countl_zero(gpr[t]); break;
            case 104: gpr[t]=0-gpr[a]; break;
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
            if(indirect && xo!=16 && xo!=528) {
                bool x=cr&(0x80000000u>>a),y=cr&(0x80000000u>>((op>>11)&31)),v;
                switch(xo) {
                case 257:v=x&&y;break;
                case 129:v=x&&!y;break;
                case 289:v=x==y;break;
                case 225:v=!(x&&y);break;
                case 33:v=!(x||y);break;
                case 449:v=x||y;break;
                case 417:v=x||!y;break;
                case 193:v=x!=y;break;
                default:throw std::runtime_error("unsupported CR operation");
                }
                Word bit=0x80000000u>>t;
                cr=v?cr|bit:cr&~bit;
                break;
            }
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
        case 7: gpr[t]=gpr[a]*imm; break;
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
