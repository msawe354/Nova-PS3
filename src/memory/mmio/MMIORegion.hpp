#pragma once
#include <cstdint>
namespace nova {
struct MMIORegion {
    virtual uint32_t read(uint32_t offset)=0;
    virtual void write(uint32_t offset,uint32_t value)=0;
    virtual ~MMIORegion()=default;
};
}
