#pragma once
#include <array>
#include <cstdint>
#include <stdexcept>
#include <vector>

namespace nova {
struct Ppu {
    using Word = std::uint32_t;
    using Address = std::uint64_t;
    std::array<Address, 32> gpr{};
    Address pc{}, lr{}, ctr{};
    Word cr{};
    bool summary_overflow{};
    std::vector<std::uint8_t> memory;

    explicit Ppu(std::size_t bytes) : memory(bytes) {}

    void check(Address a) const {
        if (a > memory.size() || memory.size() - a < 4)
            throw std::out_of_range("unmapped word");
    }

    Word load(Address a) const {
        check(a);
        Word w = 0;
        for (unsigned i = 0; i < 4; ++i)
            w = (w << 8) | memory[a + i];
        return w;
    }

    void store(Address a, Word w) {
        check(a);
        for (unsigned i = 0; i < 4; ++i)
            memory[a + i] = static_cast<std::uint8_t>(w >> (24 - 8*i));
    }

    void step() {
        if (pc & 3) throw std::runtime_error("unaligned instruction");
        const Word op = load(pc);
        const auto t = (op >> 21) & 31;
        const auto a = (op >> 16) & 31;
        const Address base = a ? gpr[a] : 0;
        const Address imm = static_cast<std::int16_t>(op);
        Address next = pc + 4;
        switch (op >> 26) {
        case 31: {
            const auto b=(op>>11)&31;
            if(op&1) throw std::runtime_error("record form unsupported");
            switch((op>>1)&1023) {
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
            check(ptr);
            check(ptr+4);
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
};
}
