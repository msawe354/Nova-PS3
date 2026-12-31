#include "cpu/ppu/PPU.hpp"
#include "timing/Timebase.hpp"
#include "FloatingPointInstructions.hpp"
#include "cpu/ppu/vmx/VMXInterpreter.hpp"
#include <atomic>

namespace nova {
void Ppu::step() {step_fetched(fetch(pc));}
void Ppu::step_fetched(Word op) {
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
        auto sum=[&](Address x,Address y,bool increment) {
            Address value=x+y+Address(increment);
            carry=value<x || (increment && value==x);
            return value;
        };
        auto floating_transfer=[&](unsigned mode,Address addr) {
            bool update=mode&1,wide=mode&2,write=mode&4;
            if(update && !a) throw std::runtime_error("invalid floating point update");
            translate(addr,wide?8:4,write?MemoryManager::Write:MemoryManager::Read);
            if(write && wide) {
                auto bits=std::bit_cast<uint64_t>(fpr[t]);
                store(addr,bits>>32);
                store(addr+4,Word(bits));
            } else if(write) store(addr,std::bit_cast<Word>(float(fpr[t])));
            else if(wide) fpr[t]=std::bit_cast<double>((Address(load(addr))<<32)|load(addr+4));
            else fpr[t]=std::bit_cast<float>(load(addr));
            if(update) gpr[a]=addr;
        };
        auto trap=[&](Address x,Address y,bool wide) {
            if(!wide) { x=Word(x); y=Word(y); }
            const auto sign=Address(1)<<(wide?63:31);
            if(((t&16) && (x^sign)<(y^sign)) || ((t&8) && (x^sign)>(y^sign)) ||
               ((t&4) && x==y) || ((t&2) && x<y) || ((t&1) && x>y))
                throw std::runtime_error("guest PPU trap");
        };
        switch (op >> 26) {
        case 2: case 3: trap(gpr[a],imm,(op>>26)==2); break;
        case 46: case 47: {
            auto addr=base+imm;
            for(unsigned r=t;r<32;++r,addr+=4) {
                if(op>>26==46) gpr[r]=load(addr); else store(addr,Word(gpr[r]));
            }
            break;
        }
        case 4: vmx::execute(vr,op,cr,vscr); break;
        case 59: case 63: floating_point(*this,op); break;
        case 8: gpr[t]=sum(~gpr[a],imm,true); break;
        case 12: case 13:
            gpr[t]=sum(gpr[a],imm,false);
            if(op>>26==13) record(gpr[t]);
            break;
        case 48: case 49: case 50: case 51:
        case 52: case 53: case 54: case 55: {
            floating_transfer(op>>26,base+imm);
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
            // MDS uses the RB field and a four-bit XO instead of
            // splitting an immediate shift around a three-bit XO (MD).
            unsigned mds=(op>>1)&15;
            if(mds==8 || mds==9) sh=gpr[(op>>11)&31]&63;
            auto v=std::rotl(gpr[t],int(sh));
            Address mask=~Address(0)>>mb;
            switch((op>>2)&7) {
            case 0: gpr[a]=v&mask; break;
            case 1: gpr[a]=v&(~Address(0)<<(63-mb)); break;
            case 2: case 3:
                mask=mb+sh<=63?mask&(~Address(0)<<sh):mask|(~Address(0)<<sh);
                gpr[a]=(v&mask)|(((op>>2)&1)?(gpr[a]&~mask):0);
                break;
            case 4: gpr[a]=v&((mds==8)?mask:(~Address(0)<<(63-mb))); break;
            default: throw std::runtime_error("unsupported rotate");
            }
            if(op&1) record(gpr[a]);
            break;
        }
        case 20: case 21: case 23: {
            unsigned mb=(op>>6)&31,me=(op>>1)&31,s=(op>>11)&31;
            // MASK(MB+32,ME+32) wraps across the WHOLE doubleword; ROTL32's
            // input is the low word replicated twice, not a zero extension.
            Address left=~Address(0)>>(32+mb),right=~Address(0)<<(31-me);
            Address mask=mb<=me?(left&right):(left|right);
            Address v=std::rotl(Word(gpr[t]),int((op>>26)==23?(gpr[s]&31):s));
            v|=v<<32;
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
                auto offset=translate(ptr,width,MemoryManager::Write);
                if(width==2) memory[offset]=gpr[t]>>8;
                memory[offset+width-1]=gpr[t];
            } else {
                auto offset=translate(ptr,width,MemoryManager::Read);
                Word value=width==1?memory[offset]:(memory[offset]<<8)|memory[offset+1];
                gpr[t]=primary==42?Address(int16_t(value)):value;
            }
            if(update) gpr[a]=ptr;
            break;
        }
        case 31: {
            const auto b=(op>>11)&31;
            auto xo=(op>>1)&1023;
            if(xo>=535 && xo<=759 && (xo&31)==23) {
                if(op&1) throw std::runtime_error("invalid indexed floating record bit");
                floating_transfer((xo-535)/32,base+gpr[b]);
                break;
            }
            if(xo==532 || xo==660 || xo==53 || xo==181 || xo==55 || xo==183 || xo==119 || xo==247 ||
               xo==279 || xo==311 || xo==343 || xo==375 || xo==407 || xo==439 ||
               xo==341 || xo==373 || xo==534 || xo==662 || xo==790 || xo==918) {
                bool update=xo&32,write=xo&128,reverse=xo>=512;
                bool sign=xo==343 || xo==375 || xo==341 || xo==373;
                if((op&1) || (update && (!a || (!write && a==t))))
                    throw std::runtime_error("invalid indexed load/store");
                unsigned width=xo==532 || xo==660 || xo==53 || xo==181?8:xo==119 || xo==247?1:
                    (xo>=279 && xo<=439 && xo!=341 && xo!=373) || xo>=790?2:4;
                auto ea=base+gpr[b];
                auto offset=translate(ea,width,write?MemoryManager::Write:MemoryManager::Read);
                Address value=0;
                for(unsigned i=0;i<width;i++) {
                    auto shift=8*(reverse?i:width-i-1);
                    if(write) memory[offset+i]=uint8_t(gpr[t]>>shift);
                    else value|=Address(memory[offset+i])<<shift;
                }
                if(!write) gpr[t]=sign?Address(width==2?int16_t(value):int32_t(value)):value;
                if(update) gpr[a]=ea;
                break;
            }
            if(xo==20 || xo==84 || xo==150 || xo==214) {
                bool write=xo==150 || xo==214;
                auto n=(xo==20 || xo==150)?4u:8u;
                auto ea=base+gpr[b];
                if((ea&(n-1)) || bool(op&1)!=write) throw std::runtime_error("invalid PPU atomic");
                auto offset=translate(ea,n,MemoryManager::Read);
                if(!write) {
                    gpr[t]=n==4?load(ea):(Address(load(ea))<<32)|load(ea+4);
                    reserved=reservations.reserve(offset,memory);
                } else {
                    bool success=ReservationTable::matches(reserved,offset,memory);
                    reserved.reset();
                    if(success) {
                        translate(ea,n,MemoryManager::Write);
                        if(n==8) store(ea,Word(gpr[t]>>32));
                        store(ea+n-4,Word(gpr[t]));
                    }
                    cr=(cr&0x0fffffffu)|(success?0x20000000u:0)|(summary_overflow?0x10000000u:0);
                }
                break;
            }
            if(xo==9 || xo==73 || xo==75) {
                auto lhs=gpr[a],rhs=gpr[b];
                if(xo==75) {
                    auto product=int64_t(int32_t(lhs))*int32_t(rhs);
                    gpr[t]=product>>32;
                } else {
                    auto lo=Address(Word(lhs))*Word(rhs);
                    auto mid=(lhs>>32)*Word(rhs)+(lo>>32);
                    auto cross=Address(Word(lhs))*(rhs>>32)+Word(mid);
                    auto hi=(lhs>>32)*(rhs>>32)+(mid>>32)+(cross>>32);
                    if(xo==73) {
                        if(lhs>>63) hi-=rhs;
                        if(rhs>>63) hi-=lhs;
                    }
                    gpr[t]=hi;
                }
                if(op&1) record(gpr[t]);
                break;
            }
            const auto kind=xo&511;
            if(kind==457 || kind==459 || kind==489 || kind==491) {
                const bool word=kind&2;
                auto x=word?Address(Word(gpr[a])):gpr[a];
                auto y=word?Address(Word(gpr[b])):gpr[b];
                bool invalid=!y;
                if(kind&32) {
                    auto lhs=word?int64_t(int32_t(x)):int64_t(x);
                    auto rhs=word?int64_t(int32_t(y)):int64_t(y);
                    invalid|=lhs==(word?INT32_MIN:INT64_MIN) && rhs==-1;
                    gpr[t]=invalid?0:lhs/rhs;
                } else gpr[t]=invalid?0:x/y;
                if(xo&512) {overflow=invalid; summary_overflow|=overflow;}
                if(op&1) record(gpr[t]);
                break;
            }
            if(xo==745 || xo==747) {
                const bool word=xo==747;
                auto x=word?int64_t(int32_t(gpr[a])):int64_t(gpr[a]);
                auto y=word?int64_t(int32_t(gpr[b])):int64_t(gpr[b]);
                auto magnitude=[](int64_t v){return v<0?0-Address(v):Address(v);};
                auto limit=(Address(1)<<(word?31:63))-((x<0)==(y<0));
                overflow=y && magnitude(x)>limit/magnitude(y);
                summary_overflow|=overflow;
                Address product=Address(x)*Address(y);
                gpr[t]=word?Address(int32_t(product)):product;
                if(op&1) record(gpr[t]);
                break;
            }
            if(xo==824 || xo==792 || xo==794 || xo==826 || xo==827) {
                bool word=xo==824 || xo==792;
                auto shift=xo==824?b:xo==792?(gpr[b]&63):xo==794?(gpr[b]&127):b+32*(xo&1);
                int64_t value=word?int64_t(int32_t(gpr[t])):int64_t(gpr[t]);
                carry=value<0 && (shift>=64 || (Address(value)&((Address(1)<<shift)-1))!=0);
                gpr[a]=value>>(shift>63?63:shift);
                if(op&1) record(gpr[a]);
                break;
            }
            // Only these XO forms treat the tenth XO bit as OE; it is
            // part of the opcode for unrelated X forms.
            Address x=gpr[a],y=gpr[b];
            bool increment=false,write_ca=true,is_add=true;
            switch(xo&511u) {
            case 266: write_ca=false; break;                       // add
            case 40: x=~x; increment=true; write_ca=false; break;  // subf
            case 104: x=~x; y=0; increment=true; write_ca=false; break; // neg
            case 10: break;                                        // addc
            case 8: x=~x; increment=true; break;                   // subfc
            case 138: increment=carry; break;                      // adde
            case 136: x=~x; increment=carry; break;                // subfe
            case 202: y=0; increment=carry; break;                 // addze
            case 200: x=~x; y=0; increment=carry; break;           // subfze
            case 234: y=UINT64_MAX; increment=carry; break;        // addme
            case 232: x=~x; y=UINT64_MAX; increment=carry; break;  // subfme
            default: is_add=false; break;
            }
            if(is_add) {
                Address value=write_ca?sum(x,y,increment):x+y+Address(increment);
                if(xo&512) {
                    // Opposite-sign summands cannot overflow, even with a
                    // carry-in. Detect sign change on the final wrapped sum.
                    overflow=(~(x^y)&(x^value))>>63;
                    summary_overflow|=overflow;
                }
                gpr[t]=value;
                if(op&1) record(value); // CR0.SO observes the updated sticky SO.
                break;
            }
            bool result_t=xo==233 || xo==235 || xo==11;
            bool result_a=xo==24 || xo==536 || xo==27 || xo==539 || xo==124 || xo==60 ||
                xo==26 || xo==58 || xo==986 || xo==922 || xo==954 || xo==444 || xo==316 ||
                xo==28 || xo==284 || xo==412 || xo==476;
            if((op&1) && !result_a && !result_t) throw std::runtime_error("record form unsupported");
            switch((op>>1)&1023) {
            case 854: // eieio
            case 598: // sync
                std::atomic_thread_fence(std::memory_order_seq_cst);
                break;
            case 54: case 86: case 982: {
                // dcbst, dcbf and icbi. Data and fetch share one backing
                // store. The JIT revalidates instruction words on entry.
                translate(base+gpr[b],1,MemoryManager::Read);
                std::atomic_thread_fence(std::memory_order_seq_cst);
                break;
            }
            case 6: case 38: {
                auto delta=(base+gpr[b])&15;
                for(unsigned i=0;i<16;i++) vr[t][i]=i+(xo==6?delta:16-delta);
                break;
            }
            case 103: case 359: case 231: case 487: {
                bool write=xo&128;
                auto addr=translate((base+gpr[b])&~Address(15),16,
                    write?MemoryManager::Write:MemoryManager::Read);
                if(write) std::memcpy(memory.data()+addr,vr[t].data(),16);
                else std::memcpy(vr[t].data(),memory.data()+addr,16);
                break;
            }
            case 7: case 39: case 71: case 135: case 167: case 199: {
                auto width=1u<<((xo>>5)&3);
                bool write=xo&128;
                auto ea=(base+gpr[b])&~Address(width-1);
                auto addr=translate(ea,width,write?MemoryManager::Write:MemoryManager::Read);
                auto lane=vr[t].data()+(ea&15);
                if(write) std::memcpy(memory.data()+addr,lane,width);
                else std::memcpy(lane,memory.data()+addr,width);
                break;
            }
            case 983: store(base+gpr[b],Word(std::bit_cast<uint64_t>(fpr[t]))); break;
            case 4: case 68: trap(gpr[a],gpr[b],xo==68); break;
            case 342: case 374: case 822: break; // dst, dstst, dss
            case 519: case 551: case 775: case 807:
            case 647: case 679: case 903: case 935: {
                const auto ea=base+gpr[b];
                const bool right=xo&32,write=xo&128;
                unsigned n=right?(ea&15):16-(ea&15);
                auto& v=vr[t];
                if(n) {
                    auto offset=translate(right?ea-n:ea,n,write?MemoryManager::Write:MemoryManager::Read);
                    auto lane=v.data()+(right?16-n:0);
                    if(write) std::memcpy(memory.data()+offset,lane,n);
                    else {v.fill(0);std::memcpy(lane,memory.data()+offset,n);}
                } else if(!write) v.fill(0);
                break;
            }
            case 533: case 597: case 661: case 725: {
                const bool indexed=!(xo&64),write=xo&128;
                const auto ea=base+(indexed?gpr[b]:0);
                unsigned count=indexed?xer_count:(b?b:32);
                for(unsigned i=0;i<count;++i) {
                    auto& r=gpr[(t+i/4)%32];
                    auto pos=translate(ea+i,1,write?MemoryManager::Write:MemoryManager::Read);
                    auto shift=24-8*(i%4);
                    if(write) memory[pos]=uint8_t(r>>shift);
                    else {
                        if(!(i%4)) r=0;
                        r|=Address(memory[pos])<<shift;
                    }
                }
                break;
            }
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
                addr=translate(addr,128,MemoryManager::Write);
                std::fill_n(memory.data()+addr,128,0);
                break;
            }
            case 87: case 215: {
                auto addr=base+gpr[b];
                bool read=((op>>1)&1023)==87;
                addr=translate(addr,1,read?MemoryManager::Read:MemoryManager::Write);
                if(read) gpr[t]=memory[addr]; else memory[addr]=gpr[t];
                break;
            }
            case 21: case 149: {
                auto addr=base+gpr[b];
                bool read=((op>>1)&1023)==21;
                translate(addr,8,read?MemoryManager::Read:MemoryManager::Write);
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
            case 284: gpr[a]=~(gpr[t]^gpr[b]); break;
            case 412: gpr[a]=gpr[t]|~gpr[b]; break;
            case 476: gpr[a]=~(gpr[t]&gpr[b]); break;
            case 60: gpr[a]=gpr[t]&~gpr[b]; break;
            case 26: gpr[a]=std::countl_zero(Word(gpr[t])); break;
            case 58: gpr[a]=std::countl_zero(gpr[t]); break;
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
            case 444: gpr[a]=gpr[t]|gpr[b]; break;
            case 316: gpr[a]=gpr[t]^gpr[b]; break;
            case 28: gpr[a]=gpr[t]&gpr[b]; break;
            case 339: case 467: {
                auto spr=a+32*b;
                if(spr==256) {
                    if(xo==339) gpr[t]=vrsave; else vrsave=Word(gpr[t]);
                    break;
                }
                if(spr==1) {
                    if(xo==339) gpr[t]=read_xer(); else write_xer(gpr[t]);
                    break;
                }
                if(spr!=8 && spr!=9) throw std::runtime_error("unknown SPR");
                auto& reg=spr==8?lr:ctr;
                if((op>>1&1023)==339) gpr[t]=reg;
                else reg=gpr[t];
                break;
            }
            default: throw std::runtime_error("unsupported PPU X form XO "+std::to_string(xo));
            }
            if(op&1) record(gpr[result_t?t:a]);
            break;
        }
        case 58: case 62: { // ld, ldu, lwa, std, stdu
            bool update=op&1, read=(op>>26)==58;
            Address ptr=base+static_cast<std::int16_t>(op&0xfffc);
            if(read && (op&3)==2) { // lwa: four bytes, sign-extended, no update
                gpr[t]=static_cast<std::int32_t>(load(ptr));
                break;
            }
            if((op&2) || (update && (!a || (read && a==t))))
                throw std::runtime_error("invalid DS form");
            translate(ptr,8,read?MemoryManager::Read:MemoryManager::Write);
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
            if(indirect && xo==150) { // isync
                std::atomic_thread_fence(std::memory_order_acquire);
                break;
            }
            if(indirect && xo==0 && !(op&0x0063f801u)) { // mcrf
                auto bits=(cr>>(28-a))&15u;
                cr=(cr&~(15u<<(28-t)))|(bits<<(28-t));
                break;
            }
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
