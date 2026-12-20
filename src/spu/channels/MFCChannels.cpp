#include "spu/SPU.hpp"
#include <string>
#include <cstdlib>
#include <cstdio>
namespace nova {
bool Spu::channel_op(Ppu* cpu,U32 code,U32 channel,Quad& data) {
    uint64_t elapsed=0;
    if(channel==0 || channel==8) {
        elapsed=timebase()-decrementer_start;
        if(!decrementer_expired && elapsed>decrementer_value) {
            events|=0x20;
            decrementer_expired=true;
        }
    }
    if(code==0x10d) {
        auto value=data[0];
        switch(channel) {
        case 1: event_mask=value; return true;
        case 2: events&=~value; return true;
        case 14: srr0=value&0x3fffc;return true;
        case 7:
            decrementer_start=timebase();
            decrementer_value=value;
            decrementer_expired=false;
            return true;
        case 16: mfc.local=value; return true;
        case 17: mfc.high=value; return true;
        case 18: mfc.ea=value; return true;
        case 19: mfc.size=value; return true;
        case 20:
            if(value>=32) throw std::runtime_error("invalid MFC tag");
            mfc.tag=value;
            return true;
        case 21: {
            if(!cpu || mfc.high) throw std::runtime_error("unavailable MFC address space");
            unsigned cmd=value&255;
            static const bool trace=std::getenv("NOVA_SPU_TRACE")!=nullptr;
            static thread_local unsigned records=0;
            if(trace && records<96) {
                std::fprintf(stderr,"DMA pc=%x cmd=%x ea=%x local=%x size=%x tag=%x\n",
                    pc,cmd,mfc.ea,mfc.local,mfc.size,mfc.tag);
                ++records;
            }
            if(cmd==0xd0 || cmd==0xb4 || cmd==0xb0 || cmd==0xb8) {
                // Atomic storage commands always transfer a reservation line.
                if(((mfc.local|mfc.ea)&127) || mfc.local>ls.size()-128)
                    throw std::runtime_error("unaligned MFC atomic EA "+std::to_string(mfc.ea)+
                        " LSA "+std::to_string(mfc.local));
                auto phys=cpu->translate(mfc.ea,128,MemoryManager::Read);
                if(cmd==0xd0) {
                    transfer(Dma::Get,*cpu,mfc.ea,mfc.local,128);
                    mfc.reservation=cpu->reservations.reserve(phys,cpu->memory);
                    mfc.atomic_status=4;
                } else {
                    bool ok=cmd!=0xb4 || ReservationTable::matches(mfc.reservation,phys,cpu->memory);
                    if(ok) transfer(Dma::Put,*cpu,mfc.ea,mfc.local,128);
                    if(cmd!=0xb8) mfc.atomic_status=cmd==0xb4?U32(!ok):2u;
                    mfc.reservation.reset();
                }
                return true;
            }
            if((cmd>=0x20 && cmd<=0x22) || (cmd>=0x40 && cmd<=0x42)) {
                transfer(cmd>=0x40?Dma::Get:Dma::Put,*cpu,mfc.ea,mfc.local,mfc.size);
                return true;
            }
            throw std::runtime_error("unsupported MFC command "+std::to_string(cmd));
        }
        case 22: mfc.mask=value; return true;
        case 23:
            if(value>2) throw std::runtime_error("invalid MFC tag update");
            if(mfc.status) return false;
            // All previous GET and PUT commands have completed before their next instruction.
            mfc.status=mfc.mask;
            events|=1;
            return true;
        }
    } else if(code==0xd) {
        switch(channel) {
        case 0:
            if(!(events&event_mask)) return false;
            data={events&event_mask};return true;
        case 8: data={decrementer_value-U32(elapsed)};return true;
        case 11: data={event_mask};return true;
        case 12: data={mfc.mask};return true;
        case 13: data={U32(interrupts_enabled)};return true;
        case 15: data={srr0};return true;
        case 27:
            if(!mfc.atomic_status) return false;
            data={*mfc.atomic_status};mfc.atomic_status.reset();return true;
        case 24:
            if(!mfc.status) return false;
            data={*mfc.status};mfc.status.reset();events&=~1u;
            return true;
        }
    } else if(code==0xf) {
        switch(channel) {
        case 0: data={U32((events&event_mask)!=0)};return true;
        case 8:case 11:case 12:case 13:case 14:case 15: data={1};return true;
        case 21: data={16};return true;
        case 23: data={U32(!mfc.status)};return true;
        case 24: data={U32(mfc.status.has_value())};return true;
        case 27: data={U32(mfc.atomic_status.has_value())};return true;
        }
    }
    throw std::runtime_error("unsupported SPU channel "+std::to_string(channel));
}
}
