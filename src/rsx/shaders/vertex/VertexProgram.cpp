#include "rsx/shaders/vertex/VertexProgram.hpp"
#include <stdexcept>

namespace nova::rsx {
bool VertexProgram::write(uint32_t method,uint32_t value) {
    if(method&3) throw std::runtime_error("unaligned GCM method");
    if(method==0x1e9c || method==0x1ea0 || method==0x1efc) {
        if(value>=capacity) throw std::runtime_error("GCM transform index outside storage");
        if(method==0x1e9c) {load=value;lanes=0;}
        if(method==0x1ea0) start=value;
        if(method==0x1efc) constant=value;
        return true;
    }
    if(method>=0xb80 && method<0xc00) {
        // Eight instruction ports share one cursor. An incomplete rewrite
        // must not replace any part of a previously committed instruction.
        const unsigned lane=(method>>2)&3;
        if(load>=capacity || lane!=lanes)
            throw std::runtime_error("invalid GCM transform instruction upload");
        pending[lanes++]=value;
        if(lanes==4) {
            code[load]=pending;
            valid.set(load++);
            lanes=0;
        }
        return true;
    }
    if(method>=0x1f00 && method<0x1fc0) {
        if(constant>=capacity) throw std::runtime_error("GCM transform constants overflow");
        const unsigned lane=(method>>2)&3;
        constants[constant][lane]=value;
        if(lane==3) ++constant;
        return true;
    }
    return false;
}
}
